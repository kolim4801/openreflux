with Ada.Text_IO;
with GNAT.OS_Lib;
with Interfaces;
with OpenReflux;
with OpenReflux.RNG;
with OpenReflux.Pak;
with System;
with OpenReflux.Match;
with OpenReflux.Seals;
with OpenReflux.Save;
with OpenReflux.Bar3D;

procedure Reflux_Sim is
   use OpenReflux;
   use type OpenReflux.Match.Match_Outcome;
   use type Interfaces.Unsigned_8;
   use type Interfaces.Unsigned_16;
   use type Interfaces.Unsigned_32;
   package R renames OpenReflux.RNG;
   package M renames OpenReflux.Match;
   package S renames OpenReflux.Save;
   package B renames OpenReflux.Bar3D;
   Save : S.Save_State;
   Bar : B.Bar3D_State;
   Blob, Corrupt : S.Save_Blob;
   Triggered : Boolean;
   Ending : Ending_Id;
   Random : R.RNG_State;
   State : M.Match_State;
   Cfg : M.Match_Config :=
     (Mode => Classic_101, Story_Stage => 1, Round_Index => 0,
      Difficulty => Diff_Straight, Player_Base_Max => 30, Active_Candles => 0,
      Active_Lost_Tier => 0, Active_Cursed_Count => 0, Coins => 999,
      One_Drink_Buff => False, Fragment_Seen => False,
      Sin_Unlocked_Mask => 127, Sin_V_Boost_Mask => 0, Soul_Trick_Ranks => [others => 0],
      Intolerant_Soul => False, Max_Hand_Size => 10, Starting_Cards => 0, Seals => 0,
      Relics => (others => <>), Party_Count => 1, PvP_Femme_Controlled => False,
      others => <>);
   OK : Boolean;
   Card : Card_Id;
   Bag : R.Card_Bag_State;
   Checks, Doubles, Cools : Natural := 0;
   Old : OpenReflux.Seals.Tray_Drink_Array;
   procedure Require (Condition : Boolean; Message : String) is
   begin
      if not Condition then
         Ada.Text_IO.Put ("FAIL: ");
         Ada.Text_IO.Put_Line (Message);
         GNAT.OS_Lib.OS_Exit (1);
      end if;
   end Require;
   procedure Check_CRC32C is
      Message : constant String := "!123456789!" with Alignment => 8;
      Expected : constant Interfaces.Unsigned_32 := 16#E3069283#;
   begin
      Require (OpenReflux.Pak.CRC32C (System.Null_Address, 0, Expected) = Expected,
               "empty CRC continues the previous value");
      Require (OpenReflux.Pak.CRC32C (Message (2)'Address, 9) = Expected,
               "CRC32C standard vector from an unaligned address");
      for Split in 0 .. 9 loop
         declare
            Prefix : constant Interfaces.Unsigned_32 := OpenReflux.Pak.CRC32C (Message (2)'Address, Interfaces.Unsigned_64 (Split));
         begin
            Require (OpenReflux.Pak.CRC32C (Message (2 + Split)'Address, Interfaces.Unsigned_64 (9 - Split), Prefix)
                     = Expected, "CRC32C split input");
         end;
      end loop;
   end Check_CRC32C;

   procedure Check_Bar_Rabbit is
      type Floor_Cells is array (0 .. 255) of Interfaces.Unsigned_8 with Component_Size => 8;
      Floor : Floor_Cells := [others => 1];
      Navigation : B.Bar_Navigation :=
        (Cells => Floor'Address, Width => 16, Height => 16, Origin => (-8.0, -8.0),
         Markers => [others => (-7.0, -7.0)], others => <>);
      Search : B.Bar3D_State;
   begin
      B.Init (Search);
      Navigation.Rabbit_Mask := 1;
      Navigation.Rabbits (0) := (-1.35, -1.28);
      Search.Pos_X := -1.35;
      Search.Pos_Z := -0.60;
      B.Step_Movement (Search, 0.0, 0.0, 0.0, 0.0, 1.0 / 60.0, Navigation => Navigation);
      Require (Search.Active_Prompt = B.Zone_Id'Pos (B.Zone_Bunny) + 1 and Search.Active_Bunny = 0,
               "bar rabbit uses its own interaction marker");
      Search.Yaw_Rad := 3.14159;
      B.Step_Movement (Search, 0.0, 0.0, 0.0, 0.0, 1.0 / 60.0, Navigation => Navigation);
      Require (Search.Active_Prompt = 0, "bar rabbit away from camera");
      Search.Yaw_Rad := 0.0;
      B.Inspect_Bunny_Spot (Search, 0);
      B.Step_Movement (Search, 0.0, 0.0, 0.0, 0.0, 1.0 / 60.0, Navigation => Navigation);
      Require (Search.Bunny_Spots_Mask = 1 and Search.Active_Prompt = 0,
               "collected bar rabbit has no repeat prompt");
   end Check_Bar_Rabbit;

   procedure Ending_Check (Expected : Ending_Id; Message : String) is
   begin
      Require (Triggered and then Ending = Expected and then
                 S.Is_Ending_Unlocked (Save, Expected), Message);
   end Ending_Check;

   procedure Loadout (Cursed, Lost, Candles, Virtue : Natural) is
   begin
      B.Set_Mirror_Loadout (Bar, Cursed, Lost, Candles, Virtue, OK);
      Require (OK, "mirror loadout");
      Save.Active.Cursed_Count := Bar.Active_Cursed_Count;
      Save.Active.Lost_Tier := Bar.Active_Lost_Tier;
      Save.Active.Candles_Left := Bar.Active_Candles;
      Save.Active.Virtue_Count := Bar.Active_Virtue_Count;
   end Loadout;

   type Goal is (Lose, Pollution, Lose_Big, Win_Big, Win, Kiss);
   function Won return Boolean is
     (State.Outcome in M.Outcome_Player_Win | M.Outcome_Player_Overkill_Win);

   procedure Story (Target : Goal; Failure : String) is
      A renames Save.Active;
      Low, High, Pick : Tray_Slot;
      Played : Boolean;
   begin
      Cfg.Mode := Save.Mode;
      Cfg.Story_Stage := A.Story_Stage;
      Cfg.Round_Index := A.Round_Index;
      Cfg.Seals := A.Seal_Mask;
      Cfg.Active_Candles := A.Candles_Left;
      Cfg.Active_Cursed_Count := A.Cursed_Count;
      Cfg.Active_Lost_Tier := A.Lost_Tier;
      Cfg.Max_Hand_Size := 3 + A.Virtue_Count;
      Cfg.Player_Base_Max := (if A.Virtue_Count = 0 then 15
                              else 10 + 2 * (Save.Player_Level - 1));
      Cfg.Fragment_Seen := Save.Goddess_Fragment_Ever_Seen;
      for Attempt in 1 .. 100_000 loop
         M.Begin_Match (State, Cfg, Random);
         for Turn in 1 .. 500 loop
            exit when State.Outcome /= M.Outcome_Ongoing;
            M.Confirm_Shuffle (State, Random);
            Low := 1;
            High := 1;
            for I in 2 .. State.Tray_Count loop
               if State.Tray_Effective_ABVs (I) < State.Tray_Effective_ABVs (Low) then
                  Low := I;
               elsif State.Tray_Effective_ABVs (I) > State.Tray_Effective_ABVs (High) then
                  High := I;
               end if;
            end loop;
            Pick := (if Target in Lose | Lose_Big then High else Low);
            if Target = Kiss and then not State.Pukey_Kiss_Used then
               for I in 1 .. State.Hand_Count loop
                  if State.Hand (I).Card = Card_Pukey_Kiss then
                     M.Play_Card (State, Random, I, High, Played);
                     exit when Played;
                  end if;
               end loop;
               if State.Pukey_Kiss_Used then
                  Pick := High;
               elsif State.Player_Intox < State.Player_Max - 4 then
                  for I in 1 .. State.Tray_Count loop
                     if State.Tray_Drinks (I) = Drink_Asmoretto then
                        Pick := I;
                        exit;
                     elsif State.Player_Intox + State.Tray_Effective_ABVs (I)
                       < State.Player_Max
                     then
                        Pick := I;
                     end if;
                  end loop;
               end if;
            elsif Target in Lose_Big | Win_Big then
               for I in 1 .. State.Hand_Count loop
                  if State.Hand (I).Card = Card_Demons_Blessing then
                     M.Play_Card (State, Random, I, High, Played);
                     exit;
                  end if;
               end loop;
            elsif Target = Pollution then
               for I in reverse 1 .. State.Hand_Count loop
                  exit when State.Cool_Off_Count_This_Match >= 3 or else State.Player_Max = 0;
                  if State.Hand (I).Card = Card_Cool_Off then
                     M.Play_Card (State, Random, I, Low, Played);
                  end if;
               end loop;
               if State.Cool_Off_Count_This_Match < 3 and then State.Player_Max > 0 then
                  for I in reverse 1 .. State.Hand_Count loop
                     if State.Hand (I).Card = Card_Resetting_Shot
                       or else (State.Hand_Count = 3 and State.Hand (I).Card = Card_Check)
                     then
                        M.Play_Card (State, Random, I, Low, Played);
                     end if;
                  end loop;
               end if;
            end if;
            if State.Phase = Phase_Prep_Cards then
               M.Enter_Glass_Pick (State);
            end if;
            if State.Phase = Phase_Glass_Pick then
               M.Pick_Player_Glass (State, Random, Pick);
            end if;
            if State.Phase = Phase_Resolution_And_Rules then
               M.Step_Femme_Turn (State, Random);
            end if;
         end loop;
         Require (State.Phase = Phase_Match_Over, "story match turn limit");
         if (case Target is
                when Lose => State.Outcome in M.Outcome_Player_Loss |
                  M.Outcome_Player_Overkill_Loss,
                when Pollution => State.Outcome = M.Outcome_Self_Pollution
                  and then State.Cool_Off_Count_This_Match = 3,
                when Lose_Big => State.Outcome = M.Outcome_Player_Overkill_Loss,
                when Win_Big => State.Outcome = M.Outcome_Player_Overkill_Win,
                when Win => Won,
                when Kiss => Won and then State.Pukey_Kiss_Used)
         then
            A.Bag := State.Bag;
            R.Get_Stream_Words (Random, R.Stream_Bottles, A.Bottles);
            if Won then
               if State.Pukey_Kiss_Used then
                  Save.Goddess_Fragment_Ever_Seen := True;
                  A.Key_Flags := A.Key_Flags or 8;
               end if;
               if A.Story_Stage = 3 and State.Outcome = M.Outcome_Player_Overkill_Win then
                  Bar.Room_Door_Unlocked := True;
                  A.Key_Flags := A.Key_Flags or 2;
               end if;
            else
               A.Has_Lost_This_Run := True;
            end if;
            return;
         end if;
      end loop;
      Require (False, Failure);
   end Story;

   procedure After_Match (Expected : Ending_Id; Message : String) is
   begin
      S.Evaluate_Ending_After_Match
        (Save, State.Player_Intox, State.Player_Max,
         State.Outcome = M.Outcome_Self_Pollution, Won, Triggered, Ending);
      Ending_Check (Expected, Message);
   end After_Match;

   procedure Inspect (Painting : B.Painting_Number; Expected : Boolean) is
   begin
      Bar.Location := (case Painting is when 1 => Loc_Room,
                       when 2 => Loc_Restroom, when 3 => Loc_Bar);
      B.Inspect_Triptych (Bar, Painting, Save.Active.Has_Lost_This_Run, Triggered);
      Require (Triggered = Expected and Bar.Pandoras_Box_Triggered = Expected,
               "ending 04 triptych order");
   end Inspect;
begin
   Check_CRC32C;
   Check_Bar_Rabbit;
   declare
      Game_Config : M.Match_Config := Cfg;
      Duel : M.Match_State;
      Duel_Random : R.RNG_State;
   begin
      Game_Config.Mode := Reflux_Extended;
      Game_Config.Soul_Trick_Ranks (Card_Heaven_Or_Hell) := 2;
      R.Init (Duel_Random, Interfaces.Unsigned_32'(21), Reflux_Extended);
      M.Begin_Match (Duel, Game_Config, Duel_Random);
      Duel.Pending_Draws := [Drink_Lucifabsinthe, Drink_None];
      M.Confirm_Shuffle (Duel, Duel_Random);
      Require (Duel.Hand_Count = 1 and then Duel.Hand (1).Card = Card_Heaven_Or_Hell
               and then Duel.Hand (1).Tier = 2,
               "an acquired soul rank upgrades the card dealt by the associated drink");
   end;
   R.Init (Random, Interfaces.Unsigned_32'(42), Reflux_Extended);
   R.Init_Card_Bag (Random, Bag);
   for I in 1 .. 10_000 loop
      R.Draw_Basic_Card (Random, Bag, Card);
      case Card is
         when Card_Check => Checks := Checks + 1;
         when Card_Double_Fist => Doubles := Doubles + 1;
         when Card_Cool_Off => Cools := Cools + 1;
         when others => Require (False, "unexpected basic card");
      end case;
   end loop;
   Require (Checks in 6_800 .. 7_200 and Doubles in 1_800 .. 2_200 and Cools in 850 .. 1_150,
            "basic card distribution");
   Cfg.Mode := Reflux_Extended;
   M.Begin_Match (State, Cfg, Random);
   State.Free_Changes_Left := 0;
   for I in 1 .. 1_000 loop
      Old := State.Lineup_Drinks;
      State.Coins := 999;
      M.Change_Lineup (State, Random, OK);
      Require (OK, "paid change rejected");
      Require (not R.Paid_Change_Matches_Lineup
        (Old (1), Old (2), Old (3), State.Lineup_Drinks (1),
         State.Lineup_Drinks (2), State.Lineup_Drinks (3)),
        "paid change repeated lineup");
   end loop;
   for Run in 1 .. 100_000 loop
      Cfg.Mode := (if Run <= 40_000 then Classic_101 else Reflux_Extended);
      Cfg.Story_Stage := (if Run > 80_000 then 6 else 1 + Run mod 5);
      Cfg.Round_Index := Run mod 99;
      Cfg.Seals := (if Run > 80_000 then 127 else 0);
      R.Init (Random, Interfaces.Unsigned_32 (Run), Cfg.Mode);
      M.Begin_Match (State, Cfg, Random);
      for Turn in 1 .. 1_000 loop
         exit when State.Outcome /= M.Outcome_Ongoing;
         Require (State.Phase = Phase_Lineup_And_Change, "unexpected turn phase");
         if R.Next_Percent (Random, R.Stream_Femme_AI) < 50 then
            M.Change_Lineup (State, Random, OK);
         end if;
         M.Confirm_Shuffle (State, Random);
         if State.Hand_Count > 0 then
            M.Play_Card (State, Random, 1, 1, OK);
         end if;
         if State.Phase = Phase_Prep_Cards then
            M.Enter_Glass_Pick (State);
         end if;
         for Pick in 1 .. 5 loop
            exit when State.Phase /= Phase_Glass_Pick;
            M.Pick_Player_Glass (State, Random, Pick);
         end loop;
         if State.Phase = Phase_Resolution_And_Rules then
            M.Step_Femme_Turn (State, Random);
         end if;
      end loop;
      Require (State.Outcome /= M.Outcome_Ongoing, "match exceeded turn limit");
   end loop;

   R.Init (Random, Interfaces.Unsigned_32'(101), Reflux_Extended);
   S.Init_Fresh (Save, Reflux_Extended);
   B.Init (Bar);
   Save.Player_Level := 20;
   Save.Earned_Lost_Tier := 3;
   Save.Earned_Cursed_Count := 3;
   Save.Earned_Candles := 3;
   Save.Earned_Virtue_Count := 7;
   Bar.Earned_Lost_Tier := Save.Earned_Lost_Tier;
   Bar.Earned_Cursed_Count := Save.Earned_Cursed_Count;
   Bar.Earned_Candles := Save.Earned_Candles;
   Bar.Earned_Virtue_Count := Save.Earned_Virtue_Count;

   Save.Active.Story_Stage := 3;
   Loadout (3, 3, 0, 7);
   Story (Lose, "01 highest ABV loss");
   After_Match (Ending_Perdition, "ending 01");

   --  Use a long round to allow five naturally dealt level-one Cool Off plays.
   Save.Active.Story_Stage := 5;
   Save.Active.Round_Index := 98;
   Loadout (3, 0, 1, 0);
   Story (Pollution, "02 three Cool Off plays");
   After_Match (Ending_Self_Pollution, "ending 02");

   Save.Active.Story_Stage := 3;
   Save.Active.Round_Index := 0;
   Loadout (3, 3, 1, 7);
   Story (Lose_Big, "03 overkill loss");
   Bar.Active_Candles := Bar.Active_Candles - 1;
   Save.Active.Candles_Left := Bar.Active_Candles;
   Save.Active.Location := Loc_Restroom_Overkill_Pending;
   S.Capture_Snapshot (Save, S.Restroom_Overkill_Stairs);
   S.Encode_Save (Save, Blob);
   Corrupt := Blob;
   Corrupt (100) := Corrupt (100) xor 1;
   S.Decode_Save (Corrupt, Save, OK);
   Require (not OK, "corrupt save accepted");
   Save.Snapshot_Occupied_Mask := 0;
   S.Decode_Save (Blob, Save, OK);
   Require (OK, "clean save rejected");
   for I in 1 .. 100 loop
      Save.Active.Location := Loc_Bar;
      S.Restore_Snapshot (Save, S.Restroom_Overkill_Stairs, OK);
      Require (OK and Save.Active.Location = Loc_Restroom_Overkill_Pending
               and Save.Active.Has_Lost_This_Run, "restore stairs snapshot");
      Bar.Location := Save.Active.Location;
      B.Climb_Restroom_Stairs (Bar, Random, Triggered);
      Save.Active.Location := Bar.Location;
      exit when Triggered;
   end loop;
   Require (Triggered, "stairs did not trigger");
   S.Apply_Bar_Ending (Save, Bar, Triggered, Ending);
   Ending_Check (Ending_Darling_Died, "ending 03");

   Save.Active.Location := Loc_Bar;
   Loadout (3, 3, 1, 7);
   for Round in 0 .. 2 loop
      Require (Save.Active.Round_Index = Round, "level 3 round progression");
      if Round = 0 then
         Story (Win_Big, "05 level 3 overkill win");
         Require (Bar.Room_Door_Unlocked, "05 room door locked");
         for Visit in 1 .. 3 loop
            Bar.Location := Loc_Bar;
            B.Enter_Femme_Room (Bar, Triggered);
            Require (Bar.One_Night_Room_Visits = Visit and Triggered = (Visit = 3),
                     "05 room visit trigger");
            if Visit = 1 then
               Inspect (1, False);
               Inspect (3, False);
               Inspect (2, False);
               Require (not S.Is_Ending_Unlocked (Save, Ending_Pandoras_Box),
                        "04 unlocked out of order");
            elsif Visit = 2 then
               Inspect (1, False);
               Inspect (2, False);
               Inspect (3, True);
               S.Apply_Bar_Ending (Save, Bar, Triggered, Ending);
               Ending_Check (Ending_Pandoras_Box, "ending 04");
            end if;
         end loop;
         S.Apply_Bar_Ending (Save, Bar, Triggered, Ending);
         Ending_Check (Ending_Lussuria, "ending 05");
         Bar.Location := Loc_Bar;
         else
         Story (Win, "level 3 win");
      end if;
      if Round < 2 then
         Save.Active.Round_Index := Save.Active.Round_Index + 1;
         if Round = 0 then
            Save.Active.Room_Visits := Bar.One_Night_Room_Visits;
            Save.Active.Triptych_Progress := Bar.Triptych_Progress;
            S.Capture_Snapshot (Save, S.Lv3_Post_First_Overkill_Room);
         end if;
      else
         Save.Active.Key_Flags := Save.Active.Key_Flags or 3;
      end if;
   end loop;
   Require (Save.Active.Key_Flags = 3, "level 3 both keys");
   S.Evaluate_Stool_Choice (Save, S.Open_Door, Triggered, Ending);
   Ending_Check (Ending_Cocytus, "ending 06");
   Loadout (1, 3, 1, 7);
   S.Evaluate_Stool_Choice (Save, S.Open_Door, Triggered, Ending);
   Ending_Check (Ending_Riveder_Le_Stelle, "ending 08");
   S.Evaluate_Stool_Choice (Save, S.Close_Hell_Fear, Triggered, Ending);
   Ending_Check (Ending_Behold_Hell_Within, "ending 07");

   S.Restore_Snapshot (Save, S.Lv3_Post_First_Overkill_Room, OK);
   Require (OK and Save.Active.Round_Index = 1, "level 3 post-overkill replay");
   Loadout (1, 3, 1, 7);
   Story (Win, "level 3 second round replay");
   Save.Active.Round_Index := Save.Active.Round_Index + 1;
   Story (Kiss, "09 Pukey Kiss victory");
   Save.Active.Key_Flags := Save.Active.Key_Flags or 3;
   Require (Save.Goddess_Fragment_Ever_Seen and Save.Active.Key_Flags = 11,
            "09 missing fragment");
   S.Evaluate_Stool_Choice (Save, S.Close_Hell_Swallow, Triggered, Ending);
   Require (not Triggered, "swallow should continue to level 4");
   Save.Active.Key_Flags := Save.Active.Key_Flags or 4;
   Save.Active.Story_Stage := 4;
   Save.Active.Round_Index := 0;
   for Round in 0 .. 2 loop
      Story (Win, "level 4 win");
      Save.Active.Round_Index := Save.Active.Round_Index + 1;
   end loop;
   S.Evaluate_Lv4_Final_Glasses (Save, Save.Active.Round_Index, True, Triggered, Ending);
   Ending_Check (Ending_Goddess_Regained, "ending 09");
   S.Evaluate_Lv4_Final_Glasses (Save, Save.Active.Round_Index, False, Triggered, Ending);
   Ending_Check (Ending_Paradise_Lost, "ending 10");
   Save.Active.Story_Stage := 5;
   Save.Active.Round_Index := 98;
   Story (Win, "11 level 5 round 99 victory");
   After_Match (Ending_Toast_To_Hell, "ending 11");
   Require (Save.Endings_Unlocked_Mask = 16#07FF#, "all endings mask");
   Ada.Text_IO.Put_Line
     ("Gate 2 PASS: 100,000 matches, 10,000 draws, 1,000 paid changes, slot 7, 11/11 endings on one profile (07FF)");
end Reflux_Sim;
