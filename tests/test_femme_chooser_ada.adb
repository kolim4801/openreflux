with Ada.Environment_Variables;
with Ada.Text_IO;
with Interfaces;
with Interfaces.C;
with Interfaces.C.Strings;
with System;
with System.Storage_Elements;
with System.Address_To_Access_Conversions;
with OpenReflux;
with OpenReflux.Match;
with OpenReflux.Pak;
with OpenReflux.RNG;
with OpenReflux.Seals;

procedure Test_Femme_Chooser_Ada is
   use OpenReflux;
   use type Interfaces.Unsigned_32;
   use type Interfaces.Unsigned_64;
   use type Interfaces.C.int;
   use type Interfaces.C.long;
   use type System.Address;
   use type OpenReflux.Match.Match_Outcome;
   package M renames OpenReflux.Match;
   package P renames OpenReflux.Pak;
   package C renames Interfaces.C;
   package CS renames Interfaces.C.Strings;
   package SE renames System.Storage_Elements;
   use SE;

   function C_Open (Path : CS.chars_ptr; Flags : C.int) return C.int
     with Import, Convention => C, External_Name => "open";
   function C_Seek (Fd : C.int; Offset : C.long; Whence : C.int) return C.long
     with Import, Convention => C, External_Name => "lseek";
   function C_Map (Addr : System.Address; Length : C.size_t; Prot, Flags, Fd : C.int;
                   Offset : C.long) return System.Address
     with Import, Convention => C, External_Name => "mmap";
   function C_Unmap (Addr : System.Address; Length : C.size_t) return C.int
     with Import, Convention => C, External_Name => "munmap";
   function C_Close (Fd : C.int) return C.int
     with Import, Convention => C, External_Name => "close";

   procedure Check (Condition : Boolean; Message : String) is
   begin
      if not Condition then
         raise Program_Error with Message;
      end if;
   end Check;

   Cfg : M.Match_Config :=
     (Mode => Classic_101, Story_Stage => 1, Round_Index => 0,
      Difficulty => Diff_Straight, Player_Base_Max => 100, Active_Candles => 0,
      Active_Lost_Tier => 0, Active_Cursed_Count => 0, Coins => 0,
      One_Drink_Buff => False, Fragment_Seen => False, Sin_Unlocked_Mask => 0,
      Sin_V_Boost_Mask => 0, Soul_Trick_Ranks => [others => 0],
      Intolerant_Soul => False, Max_Hand_Size => 3, Seals => 0,
      Relics => (others => <>), Party_Count => 1, PvP_Femme_Controlled => False,
      Starting_Cards => 0, others => <>);
   State : M.Match_State;
   Random : OpenReflux.RNG.RNG_State;
   type Values is array (Positive range <>) of Natural;
   Alcohols : constant Values := [0, 8, 9, 13, 14, 18, 19, 26, 27, 35, 36, 40, 41, 49, 54, 55, 70];
   Rounds : constant Values := [0, 2, 8, 9, 97, 98];

   procedure Setup is
   begin
      M.Begin_Match (State, Cfg, Random);
      State.Player_Intox := 0;
      State.Player_Max := 100;
      State.Femme_Max := 50;
      State.Player_Picks_Remaining := 0;
      State.Femme_Picks_Remaining := 1;
      State.Tray_Count := 1;
      State.Tray_Drinks := [others => Drink_None];
      State.Tray_Drinks (1) := Drink_Hellmouth;
      State.Tray_Base_ABVs := [others => 0];
      State.Tray_Effective_ABVs := [others => 0];
      State.Tray_Consumed_Mask := 0;
      State.Active_Rules := [others => Rule_None];
   end Setup;

   procedure Test_Simultaneous_Bust is
      Config : M.Match_Config := Cfg;
      Bout : M.Match_State;
      RNG : OpenReflux.RNG.RNG_State;

      procedure Pick_With_Splash (Iron_Ready : Boolean; Rule : Rule_Id) is
      begin
         M.Begin_Match (Bout, Config, RNG);
         Bout.Phase := Phase_Glass_Pick;
         Bout.Player_Intox := Bout.Player_Max - 5;
         Bout.Femme_Intox := Bout.Femme_Max - 2;
         Bout.Iron_Stomach_Ready := Iron_Ready;
         Bout.Active_Rules := [Rule, Rule_None];
         Bout.Tray_Count := 2;
         Bout.Tray_Drinks := [1 => Drink_Hellmouth, 2 => Drink_Hellquila, others => Drink_None];
         Bout.Tray_Base_ABVs := [1 => 5, 2 => 1, others => 0];
         Bout.Tray_Effective_ABVs := Bout.Tray_Base_ABVs;
         OpenReflux.Seals.Evaluate_Tray_Adjacency
           (Bout.Tray_Drinks, Bout.Tray_Base_ABVs, Bout.Tray_Count, True, Bout.Chemistry);
         M.Pick_Player_Glass (Bout, RNG, 1);
      end Pick_With_Splash;
   begin
      Config.Mode := Reflux_Extended;
      OpenReflux.RNG.Init (RNG, Interfaces.Unsigned_32'(1), Config.Mode);

      Pick_With_Splash (False, Rule_None);
      Check (Bout.Outcome = M.Outcome_Draw, "simultaneous bust draws");
      Check (Bout.Coins > Config.Coins, "simultaneous bust awards coins");

      Pick_With_Splash (True, Rule_None);
      Check (Bout.Outcome = M.Outcome_Player_Win and then Bout.Player_Intox < Bout.Player_Max
             and then not Bout.Iron_Stomach_Ready, "Iron Stomach saves the player");

      Pick_With_Splash (False, Rule_Last_Call);
      Check (Bout.Outcome = M.Outcome_Player_Loss and then Bout.Femme_Intox < Bout.Femme_Max,
             "Last Call saves Femme");
   end Test_Simultaneous_Bust;
begin
   Test_Simultaneous_Bust;
   OpenReflux.RNG.Init (Random, Interfaces.Unsigned_32'(1), Classic_101);
   for Stage in 1 .. 5 loop
      for Round_Index of Rounds loop
         for Alcohol of Alcohols loop
            declare
               High : constant Boolean := Stage = 4 or else
                 (Stage = 5 and then Round_Index mod 10 = 9);
               Mid : constant Boolean := (Stage in 2 .. 3 and then Alcohol >= 27)
                 or else (Stage = 5 and then Alcohol >= 36);
               Cheers : constant Interfaces.Unsigned_32 := (if High then 514 elsif Mid then 13 else 6);
               Weak : constant Interfaces.Unsigned_32 := (if High then 259 elsif Mid then 257 else 7);
               Strong : constant Interfaces.Unsigned_32 := (if High then 260 elsif Mid then 258 else 256);
            begin
               Cfg.Story_Stage := Stage;
               Cfg.Round_Index := Round_Index;
               State.Config := Cfg;
               State.Femme_Intox := Alcohol;
               Check (M.Femme_Cheers_Cue (State) = Cheers, "cheers");
               Check (M.Femme_Drink_Cue (Stage, Round_Index, Alcohol, False, False) = Weak, "weak drink");
               Check (M.Femme_Drink_Cue (Stage, Round_Index, Alcohol, True, False) = Strong, "strong drink");
               Check (M.Femme_Drink_Cue (Stage, Round_Index, Alcohol, False, True) = 260, "sealed weak");
               Check (M.Femme_Drink_Cue (Stage, Round_Index, Alcohol, True, True) = 260, "sealed strong");
            end;
         end loop;
      end loop;
   end loop;
   Cfg.Story_Stage := 4;
   Cfg.Round_Index := 2;
   Setup;
   State.Femme_Intox := 49;
   State.Tray_Base_ABVs (1) := 1;
   State.Tray_Effective_ABVs (1) := 1;
   Check (M.Predict_Femme_Defeat_Sealed (State), "stage 4 seal");
   State.Config.Story_Stage := 5;
   State.Config.Round_Index := 98;
   Check (M.Predict_Femme_Defeat_Sealed (State), "stage 5 seal");
   State.Config.Round_Index := 97;
   Check (not M.Predict_Femme_Defeat_Sealed (State), "early seal");
   State.Config.Round_Index := 98;
   State.Active_Rules (1) := Rule_Demons_Decree;
   Check (not M.Predict_Femme_Defeat_Sealed (State), "demons decree");
   State.Active_Rules (1) := Rule_Last_Call;
   Check (not M.Predict_Femme_Defeat_Sealed (State), "last call normal");
   State.Tray_Base_ABVs (1) := 11;
   State.Tray_Effective_ABVs (1) := 11;
   Check (M.Predict_Femme_Defeat_Sealed (State), "last call overkill");
   for Stage in 2 .. 5 loop
      if Stage in 2 | 5 then
         Cfg.Story_Stage := Stage;
         Cfg.Round_Index := 0;
         Setup;
         State.Phase := Phase_Resolution_And_Rules;
         State.Femme_Intox := (if Stage = 2 then 26 else 35);
         State.Tray_Base_ABVs (1) := (if Stage = 2 then 2 else 3);
         State.Tray_Effective_ABVs (1) := State.Tray_Base_ABVs (1);
         M.Step_Femme_Turn (State, Random);
         Check (State.Femme_Intox = (if Stage = 2 then 28 else 38), "post drink intox");
         Check (State.Femme_Pre_Drink_Intox = (if Stage = 2 then 26 else 35), "pre drink intox");
         Check (State.Femme_Drink_Clip = 7, "pre drink clip");
      end if;
   end loop;
   if Ada.Environment_Variables.Exists ("OPENREFLUX_TEST_PAK")
     and then Ada.Environment_Variables.Value ("OPENREFLUX_TEST_PAK")'Length > 0
   then
      declare
         package Byte_Pointers is new System.Address_To_Access_Conversions (Interfaces.Unsigned_8);
         Path : CS.chars_ptr := CS.New_String (Ada.Environment_Variables.Value ("OPENREFLUX_TEST_PAK"));
         Fd : constant C.int := C_Open (Path, 0);
         Length : C.long;
         Base : System.Address;
         Pak : P.Pak_State;
         OK, Found : Boolean;
         Start, Size : P.U64;
         P0, P1 : P.U32;
         Ignored : C.int;
         function Byte (Offset : P.U64) return P.U32 is
           (P.U32 (Byte_Pointers.To_Pointer (Base + SE.Storage_Offset (Offset)).all));
         function Short (Offset : P.U64) return P.U32 is
           (Byte (Offset) + 256 * Byte (Offset + 1));
         function Word (Offset : P.U64) return P.U32 is
           (Short (Offset) + 65_536 * Short (Offset + 2));
         procedure Asset (Kind : P.U32) is
         begin
            P.Lookup_Asset (Pak, Kind, 0, Found, Start, Size, P0, P1);
            Check (Found and then Size > 0 and then P0 = 0 and then P1 = 0, "missing table");
         end Asset;
      begin
         CS.Free (Path);
         Check (Fd >= 0, "open pak");
         Length := C_Seek (Fd, 0, 2);
         Check (Length > 0, "pak length");
         Base := C_Map (System.Null_Address, C.size_t (Length), 1, 2, Fd, 0);
         Check (Base /= SE.To_Address (SE.Integer_Address'Last), "mmap pak");
         P.Mount (Pak, Base, P.U64 (Length), OK);
         Check (OK, "mount pak");
         Asset (67);
         declare
            type Counts is array (P.Fam_Anim_Kind) of Natural;
            Seen : Counts := [others => 0];
            Expected : constant Counts := [17, 9, 9, 9, 11, 11];
         begin
            for I in P.U64 range 0 .. P.U64 (Word (Start + 4)) - 1 loop
               declare
                  Pos : constant P.U64 := Start + 40 + I * 12;
                  Kind_Number : constant Natural := Natural (Byte (Pos));
                  Level : constant P.U32 := Byte (Pos + 1);
                  Round_Condition : constant P.U32 := Byte (Pos + 2);
                  Reel : constant P.U32 := Byte (Pos + 3);
                  Low : constant P.U32 := Short (Pos + 4);
                  High : constant P.U32 := Short (Pos + 6);
                  Clip : constant P.U32 := Word (Pos + 8);
                  Samples : constant Values := Alcohols & Natural (Low);
               begin
                  Check (Kind_Number in 1 .. 6, "chooser kind");
                  declare
                     Kind : constant P.Fam_Anim_Kind := P.Fam_Anim_Kind'Val (Kind_Number - 1);
                  begin
                     Seen (Kind) := Seen (Kind) + 1;
                     for A of Samples loop
                        for Tenth in Boolean loop
                           if P.U32 (A) in Low .. High and then
                             (Round_Condition = 0 or else Round_Condition = (if Tenth then 2 else 1))
                           then
                              declare
                                 Ref : constant P.Fam_Clip_Ref := P.Select_Fam_Clip (Pak, Kind, Level, P.U32 (A), Tenth);
                              begin
                                 Check (P.U32 (Ref.Reel) = Reel and then Ref.Clip = Clip, "fam chooser row");
                              end;
                           end if;
                        end loop;
                     end loop;
                  end;
               end;
            end loop;
            Check (Seen = Expected, "fam chooser row counts");
         end;
         declare
            S : constant P.Fam_Special_Clips := P.Read_Fam_Specials (Pak);
            procedure Ref (R : P.Fam_Clip_Ref; Reel, Clip : P.U32) is
            begin
               Check (P.U32 (R.Reel) = Reel and then R.Clip = Clip, "fam special");
            end Ref;
         begin
            Ref (S.Final_Cheers, 7, 515); Ref (S.Final_Drink, 0, 260);
            Ref (S.Final_Result, 0, 268); Ref (S.Win_A, 7, 524);
            Ref (S.Win_B, 7, 512); Ref (S.Overkill_Low, 7, 510);
            Ref (S.Overkill_High, 7, 511);
         end;
         Asset (19);
         Check (Word (Start + 4) = 22, "result row count");
         for I in P.U64 range 0 .. 21 loop
            declare
               Pos : constant P.U64 := Start + 8 + I * 12;
               Strength : constant Boolean := Byte (Pos) = 1;
               Level : constant P.U32 := Byte (Pos + 1);
               Round_Condition : constant P.U32 := Byte (Pos + 2);
               Low : constant P.U32 := Short (Pos + 4);
               High : constant P.U32 := Short (Pos + 6);
               Clip : constant P.U32 := Word (Pos + 8);
               Samples : constant Values := Alcohols & Natural (Low);
            begin
               Check (Clip in 261 .. 268, "result clip range");
               for A of Samples loop
                  for Tenth in Boolean loop
                     if P.U32 (A) in Low .. High and then
                       (Round_Condition = 0 or else Round_Condition = (if Tenth then 2 else 1))
                     then
                        Check (P.Result_Clip (Pak, Level, P.U32 (A), Strength, Tenth) = Clip, "result row");
                     end if;
                  end loop;
               end loop;
            end;
         end loop;
         Asset (30);
         Check (Word (Start + 8) = 6, "victory row count");
         for I in P.U64 range 0 .. 5 loop
            declare
               Pos : constant P.U64 := Start + 12 + I * 12;
               Level : constant P.U32 := Byte (Pos);
               Round_Condition : constant P.U32 := Byte (Pos + 1);
               Low : constant P.U32 := Short (Pos + 4);
               High : constant P.U32 := Short (Pos + 6);
               Clip : constant P.U32 := Word (Pos + 8);
               Samples : constant Values := Alcohols & Natural (Low);
            begin
               Check (Clip in 2 .. 6, "victory clip range");
               for A of Samples loop
                  for Tenth in Boolean loop
                     if P.U32 (A) in Low .. High and then
                       (Round_Condition = 0 or else Round_Condition = (if Tenth then 2 else 1))
                     then
                        declare
                           V : constant P.Victory_Cues := P.Read_Victory (Pak, Level, P.U32 (A), Tenth);
                        begin
                           Check (V.Standby.Clip_Id = 1 and then V.Reaction.Clip_Id = Clip, "victory row");
                        end;
                     end if;
                  end loop;
               end loop;
            end;
         end loop;
         Ignored := C_Unmap (Base, C.size_t (Length));
         Check (Ignored = 0, "munmap");
         Ignored := C_Close (Fd);
         Check (Ignored = 0, "close");
      end;
   end if;
   Ada.Text_IO.Put_Line ("FEMME_CHOOSER_ADA_PASS");
end Test_Femme_Chooser_Ada;
