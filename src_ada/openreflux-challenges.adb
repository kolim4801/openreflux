package body OpenReflux.Challenges is
   function Mix (Value : Unsigned_64) return Unsigned_64 is
      Z : Unsigned_64 := Value + 16#9E37_79B9_7F4A_7C15#;
   begin
      Z := (Z xor Shift_Right (Z, 30)) * 16#BF58_476D_1CE4_E5B9#;
      Z := (Z xor Shift_Right (Z, 27)) * 16#94D0_49BB_1331_11EB#;
      return Z xor Shift_Right (Z, 31);
   end Mix;

   procedure Derive_Daily
     (Ymd      : Unsigned_32;
      Seed     : out Unsigned_64;
      Mutators : out Unsigned_16;
      AI       : out Unsigned_8;
      Relic    : out Seals.Relic_Id)
   is
      First_Relic : constant := Seals.Relic_Id'Pos (Seals.Alchemists_Coaster);
      Relic_Count : constant :=
        Seals.Relic_Id'Pos (Seals.Bartenders_Ear) - First_Relic + 1;
      Hash : constant Unsigned_64 := Mix (Unsigned_64 (Ymd));
      First_Bit : constant Natural := Natural (Hash mod Mutator_Count_Max);
      Second_Offset : constant Positive :=
        1 + Natural (Shift_Right (Hash, 8) mod (Mutator_Count_Max - 1));
      Second_Bit : constant Natural :=
        (First_Bit + Second_Offset) mod Mutator_Count_Max;
   begin
      Seed := Hash;
      Mutators := Shift_Left (Unsigned_16'(1), First_Bit)
        or Shift_Left (Unsigned_16'(1), Second_Bit);
      AI := 1 + Unsigned_8 (Shift_Right (Hash, 24) mod 3);
      Relic := Seals.Relic_Id'Val
        (First_Relic + Natural (Shift_Right (Hash, 40) mod Relic_Count));
   end Derive_Daily;

   function Count_Bits (Mask : Unsigned_32) return Natural is
      Remaining : Unsigned_32 := Mask;
      Count : Natural := 0;
   begin
      while Remaining /= 0 loop
         Remaining := Remaining and (Remaining - 1);
         Count := Count + 1;
      end loop;
      return Count;
   end Count_Bits;

   function Count_Mutators (Mask : Unsigned_16) return Natural is
     (Count_Bits (Unsigned_32 (Mask) and (2 ** Mutator_Count_Max - 1)));

   procedure Compute_Score_And_Grade
     (Wins, Overkills, Coins, Candles, Turns, Ascension, Mut_Count : Natural;
      Score : out Unsigned_16;
      Grade : out Unsigned_8)
   is
      Penalty : constant Integer_64 :=
        Integer_64'Min (Integer_64 (Turns) * 5, Integer_64 (Wins) * 60);
      Total : constant Integer_64 :=
        Integer_64 (Wins) * 120 + Integer_64 (Overkills) * 180
        + Integer_64 (Coins / 2) + Integer_64 (Candles) * 150
        + Integer_64 (Ascension) * 200 + Integer_64 (Mut_Count) * 125
        - Penalty;
   begin
      Score := Unsigned_16 (Integer_64'Min (Total, Integer_64 (Unsigned_16'Last)));
      Grade := (if Score >= 1_800 then 4
                elsif Score >= 1_200 then 3
                elsif Score >= 700 then 2
                else 1);
   end Compute_Score_And_Grade;

   procedure Format_Receipt
     (Ymd : Unsigned_32; Score : Unsigned_16; Grade : Unsigned_8;
      Out_Code : out Receipt_Str)
   is
      Hex : constant String (1 .. 16) := "0123456789ABCDEF";
      Hash : constant Unsigned_64 :=
        Mix (Shift_Left (Unsigned_64 (Ymd), 24)
             or Shift_Left (Unsigned_64 (Score), 8) or Unsigned_64 (Grade));
      Grade_Char : constant Character :=
        (case Grade is when 4 => 'S', when 3 => 'A', when 2 => 'B',
                       when others => 'C');
   begin
      Out_Code := "ORX-C-0000" & Character'Val (0);
      Out_Code (5) := Grade_Char;
      for I in 0 .. 3 loop
         Out_Code (7 + I) := Hex (1 + Natural (Shift_Right (Hash, (3 - I) * 4) and 15));
      end loop;
   end Format_Receipt;

   function Compact_Ymd (Ymd : Unsigned_32) return Unsigned_16 is
      Year : constant Unsigned_32 :=
        Unsigned_32'Min (2147, Unsigned_32'Max (2020, Ymd / 10_000));
      Month : constant Unsigned_32 :=
        Unsigned_32'Min (12, Unsigned_32'Max (1, Ymd / 100 mod 100));
      Day : constant Unsigned_32 :=
        Unsigned_32'Min (31, Unsigned_32'Max (1, Ymd mod 100));
   begin
      return Unsigned_16 ((Year - 2020) * 512 + Month * 32 + Day);
   end Compact_Ymd;

   procedure Record_Hall_Of_Fame
     (State : in out Save.Save_State; Score : Unsigned_16;
      Meta, Rounds : Unsigned_8; Ymd : Unsigned_32)
   is
      Entries : Save.Hof_Array renames State.Hall_Of_Fame;
   begin
      for I in Entries'Range loop
         if Score > Entries (I).Score then
            for J in reverse I + 1 .. Entries'Last loop
               Entries (J) := Entries (J - 1);
            end loop;
            Entries (I) :=
              (Score => Score, Meta => Meta, Rounds => Rounds,
               Ymd_Compact => Compact_Ymd (Ymd));
            return;
         end if;
      end loop;
   end Record_Hall_Of_Fame;

   procedure Apply_Run_Modifiers
     (Cfg : in out Match.Match_Config; Ascension : Unsigned_8;
      Mutators : Unsigned_16)
   is
      Cap_Loss : constant Natural :=
        (if (Mutators and Mut_Glass_Cannon) /= 0 then 4 else 0)
        + (if Ascension >= 3 then 2 else 0);
   begin
      if Cap_Loss /= 0 then
         Cfg.Player_Base_Max := Max_Cap_Value'Max (2, Cfg.Player_Base_Max - Cap_Loss);
      end if;
      if Ascension >= 6 then
         Cfg.Difficulty := Diff_Strong;
      end if;
      if Ascension >= 9 then
         Cfg.Active_Candles := Candle_Count'Min (1, Cfg.Active_Candles);
      end if;
   end Apply_Run_Modifiers;

   procedure Evaluate_Trophies (State : in out Save.Save_State) is
      -- Earned soul bits 35..47 track stat souls and bits 48..51 track
      -- buff souls purchased at the bar. Bits 52..53 track story keys.
      Bar_Soul_Bits : constant Unsigned_64 := (2 ** 17 - 1) * 2 ** 35;
      Key_Soul_Bits : constant Unsigned_64 := 3 * 2 ** 52;
      Puzzle_Count : constant Natural :=
        Count_Bits (State.Puzzle_Solved_Mask and 16#00FF_FFFF#);
      Ending_Count : constant Natural :=
        Count_Bits (Unsigned_32 (State.Endings_Unlocked_Mask)
                    and (2 ** (Ending_Id'Pos (Ending_Id'Last) + 1) - 1));
      Trophies : Unsigned_16 renames State.Trophies_Mask;
   begin
      -- Shop Spender, Black Bunny, Boss Femme, and Mind Reader are awarded at event time.
      if State.Win_Count > 0 then
         Trophies := Trophies or Trophy_First_Win;
      end if;
      if State.Overkill_Count > 0 then
         Trophies := Trophies or Trophy_Overkill;
      end if;
      if (State.Earned_Souls_Bitset and Bar_Soul_Bits) /= 0 then
         Trophies := Trophies or Trophy_Bar_Soul;
      end if;
      if (State.Active.Key_Flags and 7) /= 0
        or else (State.Earned_Souls_Bitset and Key_Soul_Bits) /= 0
      then
         Trophies := Trophies or Trophy_Key_Bearer;
      end if;
      if (for some Relic of State.Active.Relics =>
            Relic in Seals.Relic_Id'Pos (Seals.Alchemists_Coaster)
                    .. Seals.Relic_Id'Pos (Seals.Bartenders_Ear))
      then
         Trophies := Trophies or Trophy_Relic_Hunter;
      end if;
      if Puzzle_Count >= 6 then
         Trophies := Trophies or Trophy_Puzzle_Apprent;
      end if;
      if Puzzle_Count >= 24 then
         Trophies := Trophies or Trophy_Puzzle_Master;
      end if;
      if State.Daily_Last_Ymd /= 0 then
         Trophies := Trophies or Trophy_Daily_Finisher;
      end if;
      if State.Ascension_Unlocked >= 1 then
         Trophies := Trophies or Trophy_Ascended;
      end if;
      if State.Endless_Best_Round >= 10 then
         Trophies := Trophies or Trophy_Endless_Ten;
      end if;
      if Save.Is_Ending_Unlocked (State, Ending_Goddess_Regained)
        or else Save.Is_Ending_Unlocked (State, Ending_Toast_To_Hell)
      then
         Trophies := Trophies or Trophy_True_Goddess;
      end if;
      if Ending_Count >= 5 or else Count_Bits (Unsigned_32 (Trophies)) >= 10 then
         Trophies := Trophies or Trophy_Collector;
      end if;
   end Evaluate_Trophies;

   function Unlocked_Shader_Mask (Trophies : Unsigned_16) return Unsigned_8 is
      Mask : Unsigned_8 := 1;
   begin
      if (Trophies and (Trophy_First_Win or Trophy_Puzzle_Apprent)) /= 0 then
         Mask := Mask or 2 ** 1;
      end if;
      if (Trophies and (Trophy_Black_Bunny or Trophy_Bar_Soul
                        or Trophy_Daily_Finisher)) /= 0
      then
         Mask := Mask or 2 ** 2;
      end if;
      if (Trophies and (Trophy_Puzzle_Apprent or Trophy_Ascended)) /= 0 then
         Mask := Mask or 2 ** 3;
      end if;
      if (Trophies and (Trophy_Endless_Ten or Trophy_Boss_Femme
                        or Trophy_Overkill)) /= 0
      then
         Mask := Mask or 2 ** 4;
      end if;
      return Mask;
   end Unlocked_Shader_Mask;
end OpenReflux.Challenges;
