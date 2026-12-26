with OpenReflux.Pak;

package body OpenReflux.Save is
   use type Search_Reference.Bytes;
   Search_Offset : constant := 86;
   Soul_Trick_Offset : constant := 16#20#;
   Lust_Tip_Offset : constant := 16#2C#;
   pragma Assert (Search_Offset + Search_Reference.Stored_Size = 256);

   procedure Put (B : in out Save_Blob; P, N : Natural; V : Unsigned_64) is
   begin
      for I in 0 .. N - 1 loop
         B (P + I) := Unsigned_8 (Shift_Right (V, 8 * I) and 255);
      end loop;
   end Put;
   function Get (B : Save_Blob; P, N : Natural) return Unsigned_64 is
      V : Unsigned_64 := 0;
   begin
      for I in 0 .. N - 1 loop
         V := V or Shift_Left (Unsigned_64 (B (P + I)), 8 * I);
      end loop;
      return V;
   end Get;
   function Bit (B : Boolean) return Unsigned_64 is
   begin
      if B then return 1; else return 0; end if;
   end Bit;
   procedure Put_Core (B : in out Save_Blob; P : Natural; S : Run_Snapshot) is
      Bytes : RNG.Bag_Bytes;
      D : Integer := Integer (S.Max_Intox_Delta);
   begin
      for I in 0 .. 3 loop Put (B, P + I * 8, 8, S.Bottles (I)); end loop;
      RNG.Get_Bag_Bytes (S.Bag, Bytes);
      for I in Bytes'Range loop B (P + 32 + I) := Bytes (I); end loop;
      B (P + 56) := Unsigned_8 (S.Story_Stage);
      B (P + 57) := Unsigned_8 (S.Round_Index);
      B (P + 58) := Unsigned_8 (Location_Kind'Pos (S.Location));
      B (P + 59) := Unsigned_8 (Difficulty_Mode'Pos (S.Difficulty));
      if D < 0 then D := D + 65_536; end if;
      Put (B, P + 60, 2, Unsigned_64 (D));
      B (P + 62) := Unsigned_8 (S.Cursed_Count); B (P + 63) := Unsigned_8 (S.Lost_Tier);
      B (P + 64) := Unsigned_8 (S.Candles_Left); B (P + 65) := Unsigned_8 (S.Virtue_Count);
      B (P + 66) := S.Key_Flags; B (P + 67) := Unsigned_8 (S.Room_Visits);
      B (P + 68) := Unsigned_8 (S.Triptych_Progress); Put (B, P + 69, 1, Bit (S.Chat_Buff));
      Put (B, P + 70, 8, S.Souls_Swallowed);
      for I in S.Relics'Range loop B (P + 78 + I) := S.Relics (I); end loop;
      B (P + 81) := S.Seal_Mask;
      Put (B, P + 82, 1, Bit (S.Has_Lost_This_Run)); Put (B, P + 83, 1, Bit (S.Occupied));
      B (P + 84) := S.In_Match_Checkpoint_Pad;
      Put (B, P + 85, 1, Bit (S.Search_After_Loss));
      for I in S.Stored_Search'Range loop B (P + Search_Offset + I) := S.Stored_Search (I); end loop;
   end Put_Core;
   procedure Get_Core (B : Save_Blob; P : Natural; S : in out Run_Snapshot; Valid : out Boolean) is
      Bytes : RNG.Bag_Bytes;
      D : Integer;
      Bag_OK : Boolean;
   begin
      Valid := False;
      if B (P + 56) not in 1 .. 6 or else B (P + 57) > 98 or else
        B (P + 58) > 3 or else B (P + 59) > 1 or else
        B (P + 62) > 3 or else B (P + 63) > 3 or else B (P + 64) > 3 or else
        B (P + 65) > 7 or else B (P + 67) > 3 or else B (P + 68) > 3 or else
        B (P + 69) > 1 or else B (P + 82) > 1 or else B (P + 83) > 1 then return; end if;
      for I in Bytes'Range loop Bytes (I) := B (P + 32 + I); end loop;
      RNG.Set_Bag_Bytes (S.Bag, Bytes, Bag_OK);
      if not Bag_OK then return; end if;
      for I in 0 .. 3 loop S.Bottles (I) := Get (B, P + I * 8, 8); end loop;
      S.Story_Stage := Natural (B (P + 56)); S.Round_Index := Natural (B (P + 57));
      S.Location := Location_Kind'Val (B (P + 58)); S.Difficulty := Difficulty_Mode'Val (B (P + 59));
      D := Integer (Get (B, P + 60, 2)); if D >= 32_768 then D := D - 65_536; end if;
      S.Max_Intox_Delta := Integer_16 (D);
      S.Cursed_Count := Natural (B (P + 62)); S.Lost_Tier := Natural (B (P + 63));
      S.Candles_Left := Natural (B (P + 64)); S.Virtue_Count := Natural (B (P + 65));
      S.Key_Flags := B (P + 66); S.Room_Visits := Natural (B (P + 67));
      S.Triptych_Progress := Natural (B (P + 68)); S.Chat_Buff := B (P + 69) = 1;
      S.Souls_Swallowed := Get (B, P + 70, 8);
      for I in S.Relics'Range loop S.Relics (I) := B (P + 78 + I); end loop;
      S.Seal_Mask := B (P + 81); S.Has_Lost_This_Run := B (P + 82) = 1;
      S.Occupied := B (P + 83) = 1; S.In_Match_Checkpoint_Pad := B (P + 84);
      -- Older stair checkpoints already identify the post-overkill path by location.
      S.Search_After_Loss := B (P + 85) = 1 or else
        (S.Location = Loc_Restroom_Overkill_Pending and then S.Has_Lost_This_Run);
      for I in S.Stored_Search'Range loop S.Stored_Search (I) := B (P + Search_Offset + I); end loop;
      if S.Stored_Search /= Search_Reference.Empty_Stored
        and then not Search_Reference.Read_Stored (S.Stored_Search).Enabled
      then
         return;
      end if;
      Valid := True;
   end Get_Core;
   procedure Init_Fresh (Save : out Save_State; Mode : Ruleset_Mode) is
      R : RNG.RNG_State;
   begin
      Save := (others => <>); Save.Mode := Mode;
      RNG.Init (R, Unsigned_32'(0), Mode);
      RNG.Get_Stream_Words (R, RNG.Stream_Bottles, Save.Active.Bottles);
      RNG.Init_Card_Bag (R, Save.Active.Bag);
      Save.Active.Occupied := True;
   end Init_Fresh;
   procedure Encode_Save (Save : in out Save_State; Blob : out Save_Blob) is
      Flags : Unsigned_64 := Bit (Save.Strong_1_5x_Unlocked) * 2;
      Version : Unsigned_8 := Search_Reference.Save_Version (Save.Active.Stored_Search);
      Has_V5 : constant Boolean :=
        Save.Next_Round_Soul_Flags /= 0 or else Save.Stat_Soul_Offer_Id /= 0 or else
        Save.Buff_Soul_Offer_Id /= 0 or else Save.Cursed_Offer_Claimed /= 0 or else
        Save.Virtue_Earned_Mask /= 0 or else Save.Search_Used_And_Cap /= 0 or else Save.Shop_Seed_Offset /= 0 or else
        Save.Puzzle_Solved_Mask /= 0 or else Save.Ascension_Unlocked /= 0 or else Save.Active_Ascension /= 0 or else
        Save.Ai_Personality /= 0 or else Save.Visual_Shader_Mode /= 0 or else
        Save.Mutator_Mask /= 0 or else Save.Speed_Clock_Sec /= 0 or else Save.Endless_Best_Round /= 0 or else
        Save.Daily_Last_Ymd /= 0 or else Save.Daily_Best_Score /= 0 or else Save.Trophies_Mask /= 0 or else
        (for some Entry_Data of Save.Hall_Of_Fame => Entry_Data.Score /= 0);
   begin
      Blob := [others => 0]; Save.Monotonic_Generation := Save.Monotonic_Generation + 1;
      if Save.Mode = Reflux_Extended then Flags := Flags or 1; end if;
      Put (Blob, 0, 4, 16#5846524F#);
      if (for some Rank of Save.Soul_Trick_Ranks => Rank /= 0) then
         Version := Unsigned_8'Max (Version, 2);
      end if;
      for Snapshot of Save.Snapshots loop
         Version := Unsigned_8'Max (Version, Search_Reference.Save_Version (Snapshot.Stored_Search));
      end loop;
      -- Preserve an explicit false tip even when a room visit would trigger legacy migration.
      if Save.Lust_Tip or else (Save.Mode = Reflux_Extended and then
        (Save.Active.Room_Visits > 0 or else
         (for some S of Save.Snapshots => S.Occupied and then S.Room_Visits > 0)))
      then
         Version := 4;
      end if;
      if Has_V5 then Version := 5; end if;
      Put (Blob, 4, 2, Unsigned_64 (Version));
      Put (Blob, Lust_Tip_Offset, 1, Bit (Save.Lust_Tip));
      Put (Blob, 6, 2, Flags);
      Put (Blob, 8, 4, Unsigned_64 (Save.Monotonic_Generation));
      Put (Blob, 16#40#, 4, Unsigned_64 (Save.Total_XP_Drunk));
      Put (Blob, 16#44#, 1, Unsigned_64 (Save.Player_Level)); Put (Blob, 16#45#, 1, Unsigned_64 (Save.Earned_Candles));
      Put (Blob, 16#46#, 2, Unsigned_64 (Save.Persistent_Coins)); Put (Blob, 16#48#, 2, Unsigned_64 (Save.Endings_Unlocked_Mask));
      Put (Blob, 16#4A#, 8, Save.Achievements_Unlocked_Mask); Put (Blob, 16#52#, 8, Save.Earned_Souls_Bitset);
      Put (Blob, 16#5A#, 1, Bit (Save.Goddess_Fragment_Ever_Seen)); Put (Blob, 16#5B#, 1, Unsigned_64 (Save.Seals_Highest_Cleared));
      Put (Blob, 16#5C#, 1, Bit (Save.Seen_Riveder)); Put (Blob, 16#5D#, 1, Bit (Save.Darling_Died_Unlocked));
      Put (Blob, 16#5E#, 1, Unsigned_64 (Save.Earned_Cursed_Count)); Put (Blob, 16#5F#, 1, Unsigned_64 (Save.Earned_Lost_Tier));
      Put (Blob, 16#60#, 1, Unsigned_64 (Save.Earned_Virtue_Count)); Put (Blob, 16#61#, 4, Unsigned_64 (Save.Win_Count));
      Put (Blob, 16#65#, 4, Unsigned_64 (Save.Overkill_Count));
      for Card in Save.Trick_Ranks'Range loop
         Blob (16#68# + Card_Id'Pos (Card)) := Unsigned_8 (Save.Trick_Ranks (Card));
         Blob (Soul_Trick_Offset + Card_Id'Pos (Card) - 1) := Unsigned_8 (Save.Soul_Trick_Ranks (Card));
      end loop;
      if Has_V5 then
         Blob (16#2D#) := Save.Next_Round_Soul_Flags;
         Blob (16#2E#) := Save.Stat_Soul_Offer_Id;
         Blob (16#2F#) := Save.Buff_Soul_Offer_Id;
         Blob (16#30#) := Save.Cursed_Offer_Claimed;
         Blob (16#31#) := Save.Virtue_Earned_Mask;
         Blob (16#32#) := Save.Search_Used_And_Cap;
         Blob (16#33#) := Save.Shop_Seed_Offset;
         Put (Blob, 16#75#, 4, Unsigned_64 (Save.Puzzle_Solved_Mask));
         Blob (16#79#) := Save.Ascension_Unlocked;
         Blob (16#7A#) := Save.Active_Ascension;
         Blob (16#7B#) := Save.Ai_Personality;
         Blob (16#7C#) := Save.Visual_Shader_Mode;
         Put (Blob, 16#7D#, 2, Unsigned_64 (Save.Mutator_Mask));
         Blob (16#7F#) := Save.Speed_Clock_Sec;
         Put (Blob, 16#80#, 2, Unsigned_64 (Save.Endless_Best_Round));
         Put (Blob, 16#82#, 4, Unsigned_64 (Save.Daily_Last_Ymd));
         Put (Blob, 16#86#, 2, Unsigned_64 (Save.Daily_Best_Score));
         for I in Save.Hall_Of_Fame'Range loop
            declare
               P : constant Natural := 16#88# + 6 * I;
               Entry_Data : Hof_Entry renames Save.Hall_Of_Fame (I);
            begin
               Put (Blob, P, 2, Unsigned_64 (Entry_Data.Score));
               Blob (P + 2) := Entry_Data.Meta;
               Blob (P + 3) := Entry_Data.Rounds;
               Put (Blob, P + 4, 2, Unsigned_64 (Entry_Data.Ymd_Compact));
            end;
         end loop;
         Put (Blob, 16#B8#, 2, Unsigned_64 (Save.Trophies_Mask));
      end if;
      Put_Core (Blob, 16#C0#, Save.Active);
      for I in Save.Label'Range loop Blob (16#1C0# + I) := Save.Label (I); end loop;
      for I in Snapshot_Slot_Index loop Put_Core (Blob, 16#200# + I * 256, Save.Snapshots (I)); end loop;
      Put (Blob, 12, 4, Unsigned_64 (Pak.CRC32C (Blob (16#10#)'Address, 2544)));
   end Encode_Save;
   procedure Decode_Save (Blob : Save_Blob; Save : in out Save_State; OK : out Boolean) is
      T : Save_State;
      Valid : Boolean;
      Flags : constant Unsigned_64 := Get (Blob, 6, 2);
      Version : constant Unsigned_64 := Get (Blob, 4, 2);
   begin
      OK := False;
      if Get (Blob, 0, 4) /= 16#5846524F# or else Version not in 1 .. 5 or else
        Get (Blob, 12, 4) /= Unsigned_64 (Pak.CRC32C (Blob (16#10#)'Address, 2544)) or else
        Blob (16#44#) not in 1 .. 20 or else Blob (16#45#) > 3 or else Get (Blob, 16#46#, 2) > 999 or else
        Blob (Lust_Tip_Offset) > (if Version >= 4 then 1 else 0) or else
        Blob (16#5A#) > 1 or else Blob (16#5B#) > 7 or else Blob (16#5C#) > 1 or else Blob (16#5D#) > 1 or else
        Blob (16#5E#) > 3 or else Blob (16#5F#) > 3 or else Blob (16#60#) > 7 then return; end if;
      if (Flags and 1) /= 0 then T.Mode := Reflux_Extended; end if;
      T.Strong_1_5x_Unlocked := (Flags and 2) /= 0; T.Monotonic_Generation := Unsigned_32 (Get (Blob, 8, 4));
      T.Total_XP_Drunk := Unsigned_32 (Get (Blob, 16#40#, 4)); T.Player_Level := Integer (Blob (16#44#));
      T.Earned_Candles := Integer (Blob (16#45#)); T.Persistent_Coins := Integer (Get (Blob, 16#46#, 2));
      T.Endings_Unlocked_Mask := Unsigned_16 (Get (Blob, 16#48#, 2)); T.Achievements_Unlocked_Mask := Get (Blob, 16#4A#, 8);
      T.Earned_Souls_Bitset := Get (Blob, 16#52#, 8); T.Goddess_Fragment_Ever_Seen := Blob (16#5A#) = 1;
      T.Seals_Highest_Cleared := Integer (Blob (16#5B#)); T.Seen_Riveder := Blob (16#5C#) = 1;
      T.Darling_Died_Unlocked := Blob (16#5D#) = 1; T.Earned_Cursed_Count := Natural (Blob (16#5E#));
      T.Earned_Lost_Tier := Natural (Blob (16#5F#)); T.Earned_Virtue_Count := Natural (Blob (16#60#));
      T.Win_Count := Unsigned_32 (Get (Blob, 16#61#, 4)); T.Overkill_Count := Unsigned_32 (Get (Blob, 16#65#, 4));
      for Card in T.Trick_Ranks'Range loop
         declare
            Stored : constant Unsigned_8 := Blob (16#68# + Card_Id'Pos (Card));
            Upgrade : constant Unsigned_8 := Blob (Soul_Trick_Offset + Card_Id'Pos (Card) - 1);
         begin
            if Stored > 4 or else Upgrade > 4 or else (Version = 1 and then Upgrade /= 0) or else
              (Upgrade /= 0 and then Card in Card_Demons_Liver | Card_Bad_Buzz)
            then
               return;
            end if;
            T.Trick_Ranks (Card) := Card_Tier (Stored);
            T.Soul_Trick_Ranks (Card) := Card_Tier (Upgrade);
         end;
      end loop;
      if Version = 5 then
         T.Next_Round_Soul_Flags := Blob (16#2D#);
         T.Stat_Soul_Offer_Id := Blob (16#2E#);
         T.Buff_Soul_Offer_Id := Blob (16#2F#);
         T.Cursed_Offer_Claimed := Blob (16#30#);
         T.Virtue_Earned_Mask := Blob (16#31#);
         T.Search_Used_And_Cap := Blob (16#32#);
         T.Shop_Seed_Offset := Blob (16#33#);
         T.Puzzle_Solved_Mask := Unsigned_32 (Get (Blob, 16#75#, 4));
         T.Ascension_Unlocked := Blob (16#79#);
         T.Active_Ascension := Blob (16#7A#);
         T.Ai_Personality := Blob (16#7B#);
         T.Visual_Shader_Mode := Blob (16#7C#);
         T.Mutator_Mask := Unsigned_16 (Get (Blob, 16#7D#, 2));
         T.Speed_Clock_Sec := Blob (16#7F#);
         if T.Ascension_Unlocked > 10 or else T.Active_Ascension > 10 or else
           T.Ai_Personality > 3 or else T.Visual_Shader_Mode > 4 or else
           T.Stat_Soul_Offer_Id > 10 or else T.Buff_Soul_Offer_Id > 4 or else
           T.Cursed_Offer_Claimed > 1 or else T.Speed_Clock_Sec > 30
         then
            return;
         end if;
         T.Endless_Best_Round := Unsigned_16 (Get (Blob, 16#80#, 2));
         T.Daily_Last_Ymd := Unsigned_32 (Get (Blob, 16#82#, 4));
         T.Daily_Best_Score := Unsigned_16 (Get (Blob, 16#86#, 2));
         for I in T.Hall_Of_Fame'Range loop
            declare
               P : constant Natural := 16#88# + 6 * I;
            begin
               T.Hall_Of_Fame (I) :=
                 (Score => Unsigned_16 (Get (Blob, P, 2)),
                  Meta => Blob (P + 2),
                  Rounds => Blob (P + 3),
                  Ymd_Compact => Unsigned_16 (Get (Blob, P + 4, 2)));
            end;
         end loop;
         T.Trophies_Mask := Unsigned_16 (Get (Blob, 16#B8#, 2));
      end if;
      Get_Core (Blob, 16#C0#, T.Active, Valid);
      if not Valid or else Version < Unsigned_64 (Search_Reference.Save_Version (T.Active.Stored_Search)) then
         return;
      end if;
      for I in T.Label'Range loop T.Label (I) := Blob (16#1C0# + I); end loop;
      for I in Snapshot_Slot_Index loop
         Get_Core (Blob, 16#200# + I * 256, T.Snapshots (I), Valid);
         if not Valid or else Version < Unsigned_64 (Search_Reference.Save_Version (T.Snapshots (I).Stored_Search)) then
            return;
         end if;
         if T.Snapshots (I).Occupied then T.Snapshot_Occupied_Mask := T.Snapshot_Occupied_Mask or Shift_Left (Unsigned_8'(1), I); end if;
      end loop;
      T.Lust_Tip := Blob (Lust_Tip_Offset) = 1;
      if Version < 4 and then T.Mode = Reflux_Extended then
         -- A recorded visit already satisfied the room event in older profiles.
         T.Lust_Tip := T.Active.Room_Visits > 0 or else
           (for some Snapshot of T.Snapshots => Snapshot.Occupied and then Snapshot.Room_Visits > 0);
      end if;
      Save := T; OK := True;
   end Decode_Save;
   function Known_Trick_Rank (Save : Save_State; Card : Card_Id) return Card_Tier is
   begin
      case Card is
         when Card_Check | Card_Double_Fist | Card_Cool_Off =>
            return Card_Tier'Max (Card_Tier'Max (Save.Trick_Ranks (Card), Save.Soul_Trick_Ranks (Card)),
                                  Save.Earned_Lost_Tier + 1);
         when Card_None | Card_Demons_Liver | Card_Bad_Buzz => return 0;
         when others => return Card_Tier'Max (Save.Trick_Ranks (Card), Save.Soul_Trick_Ranks (Card));
      end case;
   end Known_Trick_Rank;

   procedure Reveal_Trick (Save : in out Save_State; Card : Card_Id; Rank : Card_Tier) is
   begin
      if Card /= Card_None and then Rank > Known_Trick_Rank (Save, Card)
        and then Card not in Card_Demons_Liver | Card_Bad_Buzz
      then
         Save.Trick_Ranks (Card) := Rank;
      end if;
   end Reveal_Trick;

   procedure Capture_Snapshot (Save : in out Save_State; Slot : Snapshot_Slot_Index) is
   begin
      Save.Snapshots (Slot) := Save.Active; Save.Snapshots (Slot).Occupied := True;
      Save.Snapshot_Occupied_Mask := Save.Snapshot_Occupied_Mask or Shift_Left (Unsigned_8'(1), Slot);
   end Capture_Snapshot;
   procedure Restore_Snapshot (Save : in out Save_State; Slot : Snapshot_Slot_Index; OK : out Boolean) is
   begin
      OK := Save.Snapshots (Slot).Occupied;
      if OK then Save.Active := Save.Snapshots (Slot); end if;
   end Restore_Snapshot;
   procedure Unlock_Ending (Save : in out Save_State; Ending : Ending_Id) is
   begin
      Save.Endings_Unlocked_Mask := Save.Endings_Unlocked_Mask or Shift_Left (Unsigned_16'(1), Ending_Id'Pos (Ending));
      if Ending = Ending_Riveder_Le_Stelle then Save.Seen_Riveder := True; end if;
      if Ending = Ending_Darling_Died then Save.Darling_Died_Unlocked := True; end if;
   end Unlock_Ending;
   function Is_Ending_Unlocked (Save : Save_State; Ending : Ending_Id) return Boolean is
   begin
      return (Save.Endings_Unlocked_Mask and Shift_Left (Unsigned_16'(1), Ending_Id'Pos (Ending))) /= 0;
   end Is_Ending_Unlocked;
   procedure Evaluate_Stool_Choice (Save : in out Save_State; Choice : Stool_Choice; Triggered : out Boolean; Ending : out Ending_Id) is
      Fragment : constant Boolean := (Save.Active.Key_Flags and 8) /= 0;
   begin
      Triggered := False; Ending := Ending_Cocytus;
      if Save.Active.Story_Stage /= 3 or else (Save.Active.Key_Flags and 3) /= 3 then return; end if;
      if Choice = Open_Door then
         if Save.Active.Cursed_Count = 3 then Ending := Ending_Cocytus; else Ending := Ending_Riveder_Le_Stelle; end if;
      elsif Choice = Close_Hell_Fear and then Fragment then Ending := Ending_Behold_Hell_Within;
      elsif not Fragment and then Save.Seen_Riveder then Ending := Ending_Behold_Hell_Within;
      else return; end if;
      Triggered := True; Unlock_Ending (Save, Ending);
   end Evaluate_Stool_Choice;
   procedure Evaluate_Lv4_Final_Glasses (Save : in out Save_State; Wins : Natural; Close_Hell : Boolean; Triggered : out Boolean; Ending : out Ending_Id) is
   begin
      Ending := Ending_Goddess_Regained; Triggered := Save.Active.Story_Stage = 4 and then Wins >= 3 and then (Save.Active.Key_Flags and 8) /= 0;
      if Triggered then
         if not Close_Hell then Ending := Ending_Paradise_Lost; end if;
         Unlock_Ending (Save, Ending);
      end if;
   end Evaluate_Lv4_Final_Glasses;
   procedure Evaluate_Ending_After_Match (Save : in out Save_State; Player_Intox, Player_Max_Intox : Integer; Entering_Glass_Pick, Won : Boolean; Triggered : out Boolean; Ending : out Ending_Id) is
   begin
      Triggered := True; Ending := Ending_Perdition;
      if Entering_Glass_Pick and then Player_Max_Intox <= 0 then Ending := Ending_Self_Pollution;
      elsif not Won and then Player_Intox >= Player_Max_Intox and then Save.Active.Candles_Left = 0 then null;
      elsif Won and then Save.Active.Story_Stage = 5 and then Save.Active.Round_Index = 98 then Ending := Ending_Toast_To_Hell;
      else Triggered := False; end if;
      if Triggered then Unlock_Ending (Save, Ending); end if;
   end Evaluate_Ending_After_Match;
   procedure Apply_Bar_Ending (Save : in out Save_State; Bar : Bar3D.Bar3D_State; Triggered : out Boolean; Ending : out Ending_Id) is
   begin
      Ending := Ending_Darling_Died; Triggered := Bar.Triggered_Ending in 3 .. 5;
      if Triggered then Ending := Ending_Id'Val (Bar.Triggered_Ending - 1); Unlock_Ending (Save, Ending); end if;
   end Apply_Bar_Ending;
end OpenReflux.Save;
