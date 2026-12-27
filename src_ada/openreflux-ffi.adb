with Ada.Numerics.Elementary_Functions;
with System.Address_To_Access_Conversions;
with System.Storage_Elements;
with OpenReflux.Bar3D;
with OpenReflux.Challenges;
with OpenReflux.Match;
with OpenReflux.Pak;
with OpenReflux.Profile_Transfer;
with OpenReflux.PvP;
with OpenReflux.Puzzles;
with OpenReflux.RNG;
with OpenReflux.Save;
with OpenReflux.Seals;
with OpenReflux.Search_Reference;
with OpenReflux.Search_Draw;

package body OpenReflux.FFI is
   use System.Storage_Elements;
   use type System.Address, Size_T, C_Float, Match.Match_Outcome;
   subtype U8 is Unsigned_8;
   subtype U16 is Unsigned_16;
   subtype U32 is Unsigned_32;
   subtype U64 is Unsigned_64;
   OK : constant U8 := 0;
   Invalid_Argument : constant U8 := 1;
   Invalid_Data : constant U8 := 2;
   Not_Ready : constant U8 := 3;
   Not_Found : constant U8 := 4;
   Too_Small : constant U8 := 5;
   Confirm : constant U32 := 1;
   Cancel : constant U32 := 2;
   View_Hand : constant U32 := 4;
   Odds_Hud : constant U32 := 8;
   Change : constant U32 := 16;
   Interact : constant U32 := 32;
   Flowchart : constant U32 := 64;
   Mirror : constant U32 := 128;
   Opening_Stem : constant U32 := 32;
   Original_Title_Stem : constant U32 := 33;
   Original_Bar_Stem : constant U32 := 34;
   Original_Loss_Stem : constant U32 := 35;
   First_Win_Stem : constant U32 := 16#5_0000#;
   type Bytes is array (Natural range <>) of U8;
   -- Keep this order in sync with enum rfx_menu_page.
   type Menu_Page is (Menu_Closed, Menu_Pause, Menu_Settings, Menu_Return_To_Title, Menu_Quit,
                       Menu_Restore_Error, Menu_Tricks, Menu_Trick_Detail, Menu_Progress, Menu_Search_Offer,
                       Menu_Difficulty, Menu_Tips, Menu_Credits, Menu_Language,
                       Menu_Bad_End_Choice, Menu_Rule_Suggest, Menu_Prologue_Skip, Menu_Audio_Video,
                       Menu_Extras_Hub, Menu_Relic_Shop, Menu_Puzzle_Select, Menu_Daily_Challenge,
                       Menu_Custom_Run, Menu_Endless_Setup, Menu_Party_Setup, Menu_Trophies);
   subtype V2_Menu_Page is Menu_Page range Menu_Extras_Hub .. Menu_Trophies;
   -- Match enum rfx_pointer_action. A pointer command is used once on the next tick.
   Pointer_Focus : constant U8 := 0;
   Pointer_Activate : constant U8 := 1;
   Pointer_Left : constant U8 := 2;
   Pointer_Right : constant U8 := 3;
   Pointer_Back : constant U8 := 4;
   Pointer_No_Row : constant U8 := 255;
   subtype Speed_Setting is U8 range 0 .. 2;
   -- Keep this range in sync with enum rfx_render_resolution.
   subtype Resolution_Setting is U8 range 0 .. 4;
   Pointer_Resolution_Base : constant U8 := 5;
   subtype Pointer_Resolution is U8 range Pointer_Resolution_Base ..
     Pointer_Resolution_Base + Resolution_Setting'Last;
   type Speed_Scale is array (Speed_Setting) of Float;
   Camera_Scale : constant Speed_Scale := [0.6, 1.0, 1.4];
   Walking_Scale : constant Speed_Scale := [0.75, 1.0, 1.25];

   Sfx_Card : constant Unsigned_16 := 8;
   Sfx_Drink : constant Unsigned_16 := 32;
   Sfx_Cheers : constant Unsigned_16 := 2 ** 10;
   Sfx_Player_Glass : constant Unsigned_16 := 2 ** 11;
   Sfx_Focus_Glass : constant Unsigned_16 := 2 ** 12;
   Sfx_Put_Glass : constant Unsigned_16 := 2 ** 13;
   Sfx_First_Win : constant Unsigned_16 := 2 ** 14;

   Drink_First_Texture : constant := 20;
   Drink_Frames : constant := 12;
   Hold_Texture : constant := 32;
   Toast_First_Texture : constant := 33;
   Toast_Frames : constant := 7;
   Drink_Ticks : constant := 30;
   Toast_Ticks : constant := 60;
   Hold_Ticks : constant := 30;

   type Victory_State is record
      Cues : OpenReflux.Pak.Victory_Cues;
      Started : Boolean := False;
      Ticks_Left : U64 := 0;
   end record;

   -- Matches rfx_soul_acquisition_phase in the bridge.
   type Key_Talk_Fade is (Talk_Steady, Talk_Enter, Talk_Reveal_Speaker, Talk_Leave);
   type Soul_Phase is (Soul_Inactive, Soul_Praying, Soul_Ready, Soul_Drinking, Soul_Result,
                       Soul_Key_Gap, Soul_Key_Reveal);

   type Engine_State is record
      Pak : OpenReflux.Pak.Pak_State;
      RNG : OpenReflux.RNG.RNG_State;
      Match : OpenReflux.Match.Match_State;
      Bar3D : OpenReflux.Bar3D.Bar3D_State;
      Furniture : OpenReflux.Bar3D.Furniture_Bounds;
      Navigation : OpenReflux.Bar3D.Bar_Navigation;
      PvP : OpenReflux.PvP.PvP_State;
      Save : OpenReflux.Save.Save_State;
      Save_Revision : Unsigned_32 := 1;
      Search : Search_Reference.Reference;
      Search_Catalog : Search_Draw.Catalog;
      Paintings : OpenReflux.Pak.Painting_Catalog;
      Keys : OpenReflux.Pak.Bar_Keys;
      Key_Media : OpenReflux.Pak.Key_Prayers;
      Key_Reveal : OpenReflux.Pak.Key_Reveal_Info;
      Key_Followup : OpenReflux.Pak.Key_Talk;
      Key_Talk_Cursor : OpenReflux.Pak.Key_Talk_Index := 0;
      Key_Talk_Choice : U8 := 0;
      Key_Talk_First, Key_Talk_Target : OpenReflux.Pak.Key_Talk_Index := 0;
      Key_Talk_Transition : Key_Talk_Fade := Talk_Steady;
      Key_Talk_Tick : U32 := 0;
      Chosen_Key, Acquired_Key : OpenReflux.Pak.Bar_Key := 0;
      Painting : OpenReflux.Pak.Painting_Index := 1;
      Painting_Row : OpenReflux.Pak.Painting_Line := 0;
      Painting_Return : Scene_Mode := Scene_Bar3D;
      Search_Preview : Boolean := False;
      Search_Focus : Search_Reference.Spot := 0;
      Soul_Media : OpenReflux.Pak.Soul_Acquisition;
      Soul_Playback : Soul_Phase := Soul_Inactive;
      Soul_Tick : U32 := 0;
      Soul_Drink : Search_Reference.Drink_Index := 0;
      Soul_Grade : Search_Reference.Soul_Rank := 1;
      Soul_Sounds : U8 := 0;
      Extra_Soul_Kind : U8 := 0;
      Extra_Soul_Id : U8 := 0;
      Extra_Soul_Price : Unsigned_16 := 0;
      Extra_Soul_Offer_Open : Boolean := False;
      Scene, Previous : Scene_Mode;
      Initialized, Pak_Mounted, Mirror_Open, Bar_Dialogue_Open : Boolean;
      Bar_Dialogue_Line, Bar_Dialogue_Next : U8 := 0;
      Bar_Dialogue_Focus : Boolean := False;
      Bar_Previous_Yaw, Bar_Previous_Pitch : Float := 0.0;
      Prev_Buttons : U32;
      Tick_Counter : U64;
      Rule_Swap_Cost_Cache : Unsigned_16;
      Last_Snapshot_Slot, Selected_Ending, Cursor : U8;
      Endings : OpenReflux.Pak.Ending_Catalog;
      Ending_Page : OpenReflux.Pak.Ending_Page;
      Ending_Page_Idx : Unsigned_16 := 0;
      Ending_Ticks_Left : U32 := 0;
      Ending_Sfx_Pulse : U8 := 0;
      Ending_Bgm_Stem : U32 := 0;
      Ending_Fade : U8 := 0;
      Ending_Return_Stem : U32 := 0;
      Trick_Sfx_Pulse : U8 := 0;
      Vfx_Kind, Vfx_Slot, Vfx_Tick, Vfx_Duration, Cutin_Kind, Cutin_Tick,
        Cutin_Duration, Cutin_Sfx_Pulse, Cutin_Pulse_Seq : U8 := 0;
      Last_Rules : OpenReflux.Match.Rule_Slots := [others => Rule_None];
      Last_Rule_Roll_Serial : Natural := 0;
      Audio_Stem_Id, Active_Clip_Id, Video_Timer_Ms : U32;
      Active_Reel_Id : U8 := 0;
      Prev_Match_Clip : U32 := 0;
      Prev_Femme_Drink : U32 := 0;
      Femme_Reaction_Reel : U8 := 0;
      Femme_Reaction_Clip : U32 := 0;
      Femme_Result_Clip : U32 := 0;
      Femme_Result_Sound_Pending : Boolean := False;
      Victory : Victory_State;
      First_Win : OpenReflux.Pak.First_Win_Info;
      First_Win_Page : OpenReflux.Pak.First_Win_Page;
      First_Win_Row : U8 := 0;
      First_Win_Delay, First_Win_Fade_Left : U32 := 0;
      First_Win_Active, First_Win_Closing, First_Win_Outro : Boolean := False;
      Femme_Reaction_Left : U64 := 0;
      Femme_Reaction_Length, Femme_Reaction_Outcome : U64 := 0;
      Femme_Reaction_Turbo : Boolean := False;
      Femme_Reaction_Voice : OpenReflux.Pak.Reaction_Voice;
      Reaction_Voice_Id : U8 := 0;
      Ui_Cursor, Ui_Flags : U8 := 0;
      Bar_Map_Open : Boolean := False;
      Title_Stem, Bar_Stem, Loss_Stem : U32 := 0;
      Stool_Menu : U8 := 0;
      Pause_Page : Menu_Page := Menu_Closed;
      Pause_Cursor : U8 := 0;
      Has_Ui_Extras : Boolean := False;
      Ending_From_Loss : Boolean := False;
      Bad_End_Pending_Choice : Boolean := False;
      Rule_Modal_Pending : Boolean := False;
      Language_Index : U8 := 0;
      Prev_Player_Level, Prev_Max_Intox, Prev_Hand_Limit, Prev_Candles : U8 := 0;
      Camera_Speed, Walking_Speed : Speed_Setting := 1;
      Invert_Camera_Y : Boolean := False;
      Render_Resolution : Resolution_Setting := 0;
      Master_Volume, Bgm_Volume, Sfx_Volume, Voice_Volume : U8 := 100;
      Fullscreen_Enabled : Boolean := False;
      Bloom_Enabled : Boolean := True;
      Rumble_Enabled : Boolean := True;
      Show_Fps : Boolean := False;
      Room_Reverb : Boolean := False;
      Pending_Pointer : U8 := Pointer_Focus;
      Has_Player_Drink, Has_Player_Toast, Has_Round_Results : Boolean := False;
      Player_Hand_Left : U32 := 0;
      Hand_Timing : OpenReflux.Pak.Hand_Timing;
      Player_Levels : OpenReflux.Pak.Player_Levels;
      Fresh_Starter, Reference_Eligible : Boolean := False;
      Player_Toast_Start : U32 := 0;
      Player_Previous_Alcohol : Integer := 0;
      Player_Previous_Rim : Boolean := False;
      Opening_Length, Opening_Left : U64 := 0;
      Prologue : OpenReflux.Pak.Prologue_Info;
      Prologue_Walk : OpenReflux.Pak.Prologue_Walk;
      Prologue_Replay_View : OpenReflux.Bar3D.Bar3D_State;
      Prologue_Wave_Left : U32 := 0;
      Prologue_Walk_Hint : Boolean := False;
      Prologue_Page : OpenReflux.Pak.Prologue_Page;
      Prologue_Row, Prologue_End, Prologue_Next, Prologue_Reveal_Left : U8 := 0;
      Prologue_Replay : Boolean := False;
      Prologue_Blackout, Prologue_Fade_Start, Prologue_Fade_Left : U8 := 0;
      Prologue_Sounds : Unsigned_16 := 0;
      Sfx_Event_Mask : Unsigned_16 := 0;
      Prev_Dir_X, Prev_Dir_Y : Integer range -1 .. 1 := 0;
      One_Shot_Reel : U8 := 0;
      One_Shot_Clip : U32 := 0;
      Overkill_Pending_Ms : U32 := 0;
      Run_Kind : U8 := 0; -- 0=Story, 1=Puzzle, 2=Daily, 3=Custom, 4=Endless, 5=Reverse Boss, 6=Pass and Play
      Puzzle_Idx : U8 := 1;
      Puzzle_Status : U8 := 0; -- 0=Playing, 1=Solved, 2=Failed
      Puzzle_Hint_Open : Boolean := False;
      Endless_Round : U16 := 0;
      Run_Wins, Run_Overkills, Run_Turns : Natural := 0;
      Run_Score : U16 := 0;
      Run_Grade : U8 := 0;
      Receipt_Code : Challenges.Receipt_Str := [others => Character'Val (0)];
      Daily_Ymd : U32 := 20261224;
      Daily_Seed : U64 := 0;
      Daily_Mutators : U16 := 0;
      Daily_AI : U8 := 0;
      Daily_Relic : Seals.Relic_Id := Seals.Relic_None;
      Turn_Clock_Ms : Natural := 0;
      Turn_Clock_Sub : Natural range 0 .. 2 := 0;
      Pass_Play_Turn : U8 := 0; -- 0=P1, 1=Curtain to Femme, 2=Femme, 3=Curtain to P1
      Reverse_Boss_Active : Boolean := False;
      Challenger_Timer : Natural := 0;
      Shop_Relics, Shop_Prices : U8_Array_3 := [others => 0];
      Restroom_Pitstop_Open : Boolean := False;
      Prev_Hover_Slot : U8 := 0;
      Prev_Match_Phase : Match_Phase := Phase_Lineup_And_Change;
      V2_Menu_Back : Menu_Page := Menu_Closed;
      Story_Mode : Ruleset_Mode := Classic_101;
      Has_Story_Backup : Boolean := False;
      Story_Active : OpenReflux.Save.Run_Snapshot;
      Story_Coins : Coin_Balance := 0;
      Story_Next_Round_Flags : U8 := 0;
      Story_RNG : OpenReflux.RNG.RNG_State;
      Pitstop_Return_Pending : Boolean := False;
      JSON : Bytes (0 .. 4095);
   end record;

   package Pointers is new System.Address_To_Access_Conversions (Engine_State);
   Engine_Addr : System.Address := System.Null_Address;
   function Ready return Boolean is
     (Engine_Addr /= System.Null_Address and then
        Pointers.To_Pointer (Engine_Addr).Initialized);

   procedure Copy (Dest, Source : System.Address; Count : Natural) is
      Src : Bytes (1 .. Count) with Import, Address => Source;
      Dst : Bytes (1 .. Count) with Import, Address => Dest;
   begin
      Dst := Src;
   end Copy;

   function Flag (Value : Boolean) return U8 is (Boolean'Pos (Value));

   procedure Bump_Save_Revision (E : in out Engine_State) is
   begin
      E.Save_Revision := E.Save_Revision + 1;
   end Bump_Save_Revision;

   procedure Refresh_Shop (E : in out Engine_State) is
      Prices : constant array (U8 range 1 .. 8) of U8 :=
        [60, 70, 75, 65, 80, 70, 95, 85];
      Seed : constant U32 := U32 (E.Save.Shop_Seed_Offset) + E.Save.Win_Count + U32 (E.Endless_Round);
      Slot : Natural := E.Shop_Relics'First;
   begin
      -- At most three of the eight relics can already be equipped.
      for Offset in 0 .. 7 loop
         declare
            Relic : constant U8 := 1 + U8 ((Seed + U32 (Offset)) mod 8);
         begin
            if (for all Equipped of E.Save.Active.Relics => Equipped /= Relic) then
               E.Shop_Relics (Slot) := Relic;
               E.Shop_Prices (Slot) := Prices (Relic);
               exit when Slot = E.Shop_Relics'Last;
               Slot := Slot + 1;
            end if;
         end;
      end loop;
   end Refresh_Shop;

   function Apply_Relic_Buy (E : in out Engine_State; Slot_Idx : U8) return U8 is
      S renames E.Save;
      Slot : constant Natural := Natural (Slot_Idx);
      Coins : constant Coin_Balance := (if E.Run_Kind = 1 then S.Persistent_Coins else E.Match.Coins);
      Equip : Natural := S.Active.Relics'Last;
   begin
      if E.Run_Kind = 2 then return Not_Ready; end if;
      if Slot not in E.Shop_Relics'Range then return Invalid_Argument; end if;
      if E.Shop_Relics (Slot) = 0 then return Not_Found; end if;
      if Coins < Natural (E.Shop_Prices (Slot)) then return Not_Ready; end if;
      for I in S.Active.Relics'Range loop
         if S.Active.Relics (I) = 0 then
            Equip := I;
            exit;
         end if;
      end loop;
      S.Persistent_Coins := Coins - Natural (E.Shop_Prices (Slot));
      if E.Run_Kind /= 1 then E.Match.Coins := S.Persistent_Coins; end if;
      S.Active.Relics (Equip) := E.Shop_Relics (Slot);
      E.Shop_Relics (Slot) := 0;
      E.Shop_Prices (Slot) := 0;
      S.Trophies_Mask := S.Trophies_Mask or Challenges.Trophy_Relic_Hunter or Challenges.Trophy_Shop_Spender;
      Challenges.Evaluate_Trophies (S);
      Bump_Save_Revision (E);
      return OK;
   end Apply_Relic_Buy;

   procedure Leave_V2_Run (E : in out Engine_State) is
   begin
      if E.Has_Story_Backup then
         E.Save.Mode := E.Story_Mode;
         E.Save.Active := E.Story_Active;
         E.Save.Persistent_Coins := E.Story_Coins;
         E.Save.Next_Round_Soul_Flags := E.Story_Next_Round_Flags;
         E.RNG := E.Story_RNG;
         E.Match.Coins := E.Save.Persistent_Coins;
         E.Match.Bag := E.Save.Active.Bag;
         E.Bar3D.Active_Cursed_Count := E.Save.Active.Cursed_Count;
         E.Bar3D.Active_Lost_Tier := E.Save.Active.Lost_Tier;
         E.Bar3D.Active_Candles := E.Save.Active.Candles_Left;
         E.Bar3D.Active_Virtue_Count := E.Save.Active.Virtue_Count;
         E.Bar3D.Location := E.Save.Active.Location;
         E.Bar3D.One_Night_Room_Visits := E.Save.Active.Room_Visits;
         E.Bar3D.Triptych_Progress := E.Save.Active.Triptych_Progress;
         E.Bar3D.One_Drink_Chat_Buff := E.Save.Active.Chat_Buff;
         E.Has_Story_Backup := False;
      end if;
      E.Run_Kind := 0;
      E.Reverse_Boss_Active := False;
      E.Pass_Play_Turn := 0;
      E.Turn_Clock_Ms := 0;
      E.Turn_Clock_Sub := 0;
      E.Restroom_Pitstop_Open := False;
      E.Pitstop_Return_Pending := False;
   end Leave_V2_Run;

   procedure Clear_Extra_Soul_Offer (E : in out Engine_State) is
   begin
      E.Extra_Soul_Kind := 0;
      E.Extra_Soul_Id := 0;
      E.Extra_Soul_Price := 0;
      E.Extra_Soul_Offer_Open := False;
   end Clear_Extra_Soul_Offer;

   function Stage5_Skip_Can_Advance10 (E : Engine_State) return Boolean is
     (E.Save.Active.Round_Index <= 88 and then E.Match.Coins >= 800);

   function Search_Capacity_For_Intox (Alcohol : Intox_Value) return U8 is
     (U8 (Integer'Max (1, Integer'Min (4, 1 + Integer (Alcohol) / 5))));

   function Search_Exhausted (S : Save.Save_State) return Boolean is
      Used : constant U8 := S.Search_Used_And_Cap and 15;
      Cap : constant U8 := Shift_Right (S.Search_Used_And_Cap, 4);
   begin
      return Cap > 0 and then Used >= Cap;
   end Search_Exhausted;

   procedure Spend_Search_Use (E : in out Engine_State) is
      Used : constant U8 := E.Save.Search_Used_And_Cap and 15;
      Cap : constant U8 := Shift_Right (E.Save.Search_Used_And_Cap, 4);
   begin
      if Cap > 0 and then Used < Cap then
         E.Save.Search_Used_And_Cap := Shift_Left (Cap, 4) or (Used + 1);
         Bump_Save_Revision (E);
      end if;
   end Spend_Search_Use;

   procedure Trigger_Rule_Cutin (E : in out Engine_State) is
      M renames E.Match;
      function Category (Rule : Rule_Id) return U8 is
      begin
         case Rule is
            when Rule_Water_Chaser | Rule_Hellspirytus | Rule_Astaquila |
                 Rule_Sudden_Death | Rule_Armageddon => return 0;
            when Rule_Double | Rule_Triple | Rule_Demons_Decree |
                 Rule_Last_Call | Rule_Femmes_Blessing | Rule_Trick_Tax => return 1;
            when Rule_Chaos_Trick | Rule_Brain_Fog | Rule_Limit | Rule_Hangover => return 2;
            when Rule_None => return 0;
         end case;
      end Category;
      Cutin, Sfx : U8 := 0;
   begin
      if M.Active_Rules (1) /= Rule_None and then M.Active_Rules (2) /= Rule_None then
         declare
            A : constant U8 := Category (M.Active_Rules (1));
            B : constant U8 := Category (M.Active_Rules (2));
            C1 : constant U8 := U8'Min (A, B);
            C2 : constant U8 := U8'Max (A, B);
         begin
            Cutin := (if C1 = 0 then 4 + C2 else 5 + C1 + C2);
            Sfx := (if Match.Fam_Table_Level (M.Config.Story_Stage, M.Config.Round_Index) >= 4
                    then 5 else 4);
         end;
      elsif M.Active_Rules (1) /= Rule_None then
         Cutin := Category (M.Active_Rules (1)) + 1;
         Sfx := Cutin;
      elsif M.Active_Rules (2) /= Rule_None then
         Cutin := Category (M.Active_Rules (2)) + 1;
         Sfx := Cutin;
      end if;
      if Cutin /= 0 then
         E.Cutin_Kind := Cutin;
         E.Cutin_Tick := 0;
         E.Cutin_Duration := 54;
         E.Cutin_Pulse_Seq := (E.Cutin_Pulse_Seq + 1) and 15;
         E.Cutin_Sfx_Pulse := Shift_Left (E.Cutin_Pulse_Seq, 4) or Sfx;
      end if;
   end Trigger_Rule_Cutin;

   procedure Sync_Bar_Extra_Spots (E : in out Engine_State) is
      S renames E.Save;
   begin
      E.Bar3D.Stat_Soul_Available := not S.Active.Search_After_Loss and then not Search_Exhausted (S) and then S.Stat_Soul_Offer_Id in 1 .. 10;
      E.Bar3D.Buff_Soul_Available := not S.Active.Search_After_Loss and then not Search_Exhausted (S) and then S.Buff_Soul_Offer_Id in 1 .. 4;
      E.Bar3D.Relic_Shop_Available := S.Mode = Reflux_Extended and then not S.Active.Search_After_Loss;
   end Sync_Bar_Extra_Spots;

   function Cursed_Mirror_Ready (E : Engine_State) return Boolean is
     (E.Save.Active.Search_After_Loss and then E.Bar3D.Earned_Cursed_Count < 3
      and then E.Save.Cursed_Offer_Claimed = 0);

   procedure Set_Shader_Mode (E : in out Engine_State; Mode : U8) is
      Clamped : constant U8 := U8'Min (Mode, 4);
   begin
      if E.Save.Visual_Shader_Mode /= Clamped then
         E.Save.Visual_Shader_Mode := Clamped;
         Bump_Save_Revision (E);
      end if;
   end Set_Shader_Mode;

   procedure Sync (E : in out Engine_State) is
      B renames E.Bar3D;
      S renames E.Save;
      A renames S.Active;
   begin
      if E.Run_Kind = 1 then return; end if;
      RNG.Get_Stream_Words (E.RNG, RNG.Stream_Bottles, A.Bottles);
      A.Bag := E.Match.Bag;
      if S.Persistent_Coins /= E.Match.Coins then
         S.Persistent_Coins := E.Match.Coins;
         Bump_Save_Revision (E);
      end if;
      S.Earned_Souls_Bitset := B.Earned_Souls_Mask;
      S.Earned_Cursed_Count := B.Earned_Cursed_Count;
      S.Earned_Lost_Tier := B.Earned_Lost_Tier;
      S.Earned_Candles := B.Earned_Candles;
      S.Earned_Virtue_Count := B.Earned_Virtue_Count;
      A.Cursed_Count := B.Active_Cursed_Count;
      A.Lost_Tier := B.Active_Lost_Tier;
      A.Candles_Left := B.Active_Candles;
      A.Virtue_Count := B.Active_Virtue_Count;
      A.Location := B.Location;
      A.Room_Visits := B.One_Night_Room_Visits;
      A.Triptych_Progress := B.Triptych_Progress;
      A.Chat_Buff := B.One_Drink_Chat_Buff;
   end Sync;

   procedure Capture (E : in out Engine_State; Slot : Save.Snapshot_Slot_Index) is
   begin
      Sync (E);
      Save.Capture_Snapshot (E.Save, Slot);
      Bump_Save_Revision (E);
      E.Last_Snapshot_Slot := U8 (Slot);
   end Capture;

   procedure Visit (E : in out Engine_State; Place : Location_Kind) is
   begin
      E.Video_Timer_Ms := 0;
      E.Overkill_Pending_Ms := 0;
      E.Femme_Reaction_Left := 0;
      E.Femme_Result_Clip := 0;
      E.Femme_Result_Sound_Pending := False;
      E.Player_Hand_Left := 0;
      E.Victory := (others => <>);
      E.First_Win_Active := False;
      E.First_Win_Closing := False;
      E.First_Win_Outro := False;
      E.First_Win_Fade_Left := 0;
      E.First_Win_Row := 0;
      E.First_Win_Delay := 0;
      E.First_Win_Page := (others => <>);
      E.Ui_Cursor := 0;
      E.Stool_Menu := 0;
      E.Bar_Dialogue_Open := False;
      E.Bar_Dialogue_Line := 0;
      E.Bar_Dialogue_Next := 0;
      E.Key_Talk_Cursor := 0;
      E.Key_Talk_Choice := 0;
      E.Key_Talk_First := 0;
      E.Key_Talk_Target := 0;
      E.Key_Talk_Transition := Talk_Steady;
      E.Key_Talk_Tick := 0;
      E.Bar_Dialogue_Focus := False;
      E.Search_Focus := 0;
      E.Chosen_Key := 0;
      E.Acquired_Key := 0;
      E.Soul_Playback := Soul_Inactive;
      E.Soul_Sounds := 0;
      E.Pause_Page := Menu_Closed;
      E.Bad_End_Pending_Choice := False;
      E.Rule_Modal_Pending := False;
      E.Bar3D.Location := Place;
      E.Bar3D.Pos_X := 0.0;
      E.Bar3D.Pos_Z := 0.0;
      E.Bar3D.Yaw_Rad := 0.0;
      E.Bar3D.Pitch_Rad := 0.0;
      E.Bar3D.Active_Prompt := 0;
      E.Mirror_Open := False;
      E.Bar_Dialogue_Open := False;
      E.Scene := (case Place is
                     when Loc_Bar => Scene_Bar3D,
                     when Loc_Room => Scene_Room3D,
                     when others => Scene_Restroom3D);
   end Visit;

   function Base_Max (E : Engine_State) return Positive is
      Level : constant Player_Lvl := E.Save.Player_Level;
      Local_Max : constant Natural := E.Player_Levels (Level).Alcohol_Max;
   begin
      return (if Local_Max > 0 then Local_Max else 10 + 2 * (Level - 1));
   end Base_Max;

   function Key_Flag (Key : Pak.Story_Key) return U8 is
     (Shift_Left (U8'(1), Key - 1));

   function Key_Soul (Key : Pak.Story_Key) return U64 is
     (Shift_Left (U64'(1), 51 + Key));

   function Uses_Mirror_Key (E : Engine_State) return Boolean is
     (E.PvP.Connected_Mask = 0
      and then E.Save.Active.Story_Stage in Pak.Story_Key
      and then E.Keys (E.Save.Active.Story_Stage).Wins > 0);

   function Ready_Key (E : Engine_State) return Pak.Bar_Key is
      A renames E.Save.Active;
   begin
      if Uses_Mirror_Key (E) and then E.Scene = Scene_Bar3D and then not A.Search_After_Loss
        and then A.Round_Index >= E.Keys (A.Story_Stage).Wins
        and then (A.Key_Flags and Key_Flag (A.Story_Stage)) = 0
      then
         return A.Story_Stage;
      end if;
      return 0;
   end Ready_Key;

   function Hand_Limit (E : Engine_State) return Hand_Slot is
      Row : Pak.Player_Level_Row renames E.Player_Levels (E.Save.Player_Level);
      Bonus : Natural := 0;
   begin
      for Key in Pak.Story_Key loop
         if (E.Save.Earned_Souls_Bitset and Key_Soul (Key)) /= 0 then
            Bonus := Bonus + E.Keys (Key).Hand_Bonus;
         end if;
      end loop;
      return Hand_Slot'Min (Hand_Slot'Last, (if Row.Alcohol_Max > 0 then Row.Hand_Limit else 3) + Bonus);
   end Hand_Limit;

   function Level_Cost (E : Engine_State; Level : Player_Lvl) return U32 is
      Row : Pak.Player_Level_Row renames E.Player_Levels (Level);
   begin
      return (if E.Save.Active.Difficulty = Diff_Strong then Row.Strong_XP else Row.Straight_XP);
   end Level_Cost;

   function Starting_XP (E : Engine_State) return U32 is
      Total : U32 := 0;
   begin
      for Level in Player_Lvl'First .. E.Save.Player_Level loop
         Total := Total + Level_Cost (E, Level);
      end loop;
      return Total;
   end Starting_XP;

   function Level_LP (Level : Player_Lvl) return Candle_Count is
     (if Level >= 10 then 3 elsif Level >= 6 then 2 elsif Level >= 3 then 1 else 0);

   function Configuration (E : Engine_State) return Match.Match_Config;

   function Effective_Player_Max (Cfg : Match.Match_Config) return Max_Cap_Value is
     (Max_Cap_Value'Min
        (Max_Cap_Value'Last,
         Cfg.Player_Base_Max +
           (if Cfg.Mode = Reflux_Extended
              and then Seals.Has_Relic (Cfg.Relics, Seals.Iron_Stomach)
            then 6 else 0)));

   procedure Award_Match_XP (E : in out Engine_State) is
      S renames E.Save;
      Award : constant U32 := E.Match.Alcohol_Drunk;
      Spent : constant U32 := Starting_XP (E);
      Bank, Cost : U32;
   begin
      if E.Player_Levels (Player_Lvl'First).Alcohol_Max = 0 or else Award = 0 then return; end if;
      S.Total_XP_Drunk := U32'Min (U32'Last - Award, U32'Max (Spent, S.Total_XP_Drunk)) + Award;
      Bank := S.Total_XP_Drunk - Spent;
      while S.Player_Level < Player_Lvl'Last loop
         Cost := Level_Cost (E, S.Player_Level + 1);
         exit when Bank < Cost;
         Bank := Bank - Cost;
         S.Player_Level := S.Player_Level + 1;
      end loop;
      declare
         Target_Candles : constant Candle_Count := Level_LP (S.Player_Level);
      begin
         if Target_Candles > S.Earned_Candles then
            declare
               Gained : constant Natural := Target_Candles - S.Earned_Candles;
            begin
               S.Earned_Candles := Target_Candles;
               E.Bar3D.Earned_Candles := Target_Candles;
               E.Bar3D.Active_Candles :=
                 Candle_Count'Min (Candle_Count'Last, E.Bar3D.Active_Candles + Gained);
               S.Active.Candles_Left := E.Bar3D.Active_Candles;
            end;
         end if;
      end;
      if E.Scene /= Scene_Tabletop then
         E.Match.Config := Configuration (E);
         E.Match.Player_Max := Effective_Player_Max (E.Match.Config);
      end if;
      if E.PvP.Connected_Mask = 0 and then E.Selected_Ending = 0 then
         E.Pause_Page := Menu_Progress;
      end if;
   end Award_Match_XP;

   function Configuration (E : Engine_State) return Match.Match_Config is
      S renames E.Save;
      A renames S.Active;
      Held : Seals.Relic_State;
      Unlocked : U8 := 0;
      Boost : U8 := Search_Reference.Pending_Boosts (A.Stored_Search);
      Cfg : Match.Match_Config;
   begin
      if E.Run_Kind = 2 then
         Cfg := (Mode => Reflux_Extended, Story_Stage => 6, Round_Index => A.Round_Index,
                 Difficulty => Diff_Straight, Player_Base_Max => 24,
                 Active_Candles => A.Candles_Left, Active_Lost_Tier => 1,
                 Active_Cursed_Count => 0, Coins => S.Persistent_Coins,
                 One_Drink_Buff => False, Fragment_Seen => True,
                 Sin_Unlocked_Mask => 127, Sin_V_Boost_Mask => 0, Soul_Trick_Ranks => [others => 0],
                 Intolerant_Soul => False, Next_Round_Blessed => False,
                 Next_Round_Drunkard => False, Next_Round_Miser => False,
                 Max_Hand_Size => 4, Seals => 0,
                 Relics => (Held => [1 => E.Daily_Relic, others => Seals.Relic_None]),
                 Starting_Cards => 0, Party_Count => 1, PvP_Femme_Controlled => False,
                 Ai_Personality => Natural (E.Daily_AI), Ascension_Level => 0,
                 Mutator_Mask => E.Daily_Mutators, Reverse_Boss_Mode => False,
                 Dual_Rules_Always => False, Endless_Mode => False, Endless_Round => 0, Puzzle_Legacy_Tax => False);
         Challenges.Apply_Run_Modifiers (Cfg, 0, Cfg.Mutator_Mask);
         return Cfg;
      end if;
      for I in A.Relics'Range loop
         if A.Relics (I) <= Seals.Relic_Id'Pos (Seals.Relic_Id'Last) then
            Held.Held (I + 1) := Seals.Relic_Id'Val (A.Relics (I));
         end if;
      end loop;
      for I in 0 .. 6 loop
         if (A.Souls_Swallowed and Shift_Left (U64'(1), I * 5)) /= 0 then
            Unlocked := Unlocked or Shift_Left (U8'(1), I);
         end if;
         if (A.Souls_Swallowed and Shift_Left (U64'(16), I * 5)) /= 0 then
            Boost := Boost or Shift_Left (U8'(1), I);
         end if;
      end loop;
      Cfg := (Mode => S.Mode, Story_Stage => A.Story_Stage, Round_Index => A.Round_Index,
              Difficulty => A.Difficulty, Player_Base_Max => Integer'Max
                (0, Integer'Min (500,
                   Base_Max (E) + A.Virtue_Count * 5 + Bar3D.Cursed_Max_Bonus (A.Cursed_Count)
                   + (if (S.Next_Round_Soul_Flags and 2) /= 0 then 6 else 0)
                   + Integer (A.Max_Intox_Delta))),
              Active_Candles => A.Candles_Left, Active_Lost_Tier => A.Lost_Tier,
              Active_Cursed_Count => A.Cursed_Count, Coins => S.Persistent_Coins,
              One_Drink_Buff => A.Chat_Buff, Fragment_Seen => S.Goddess_Fragment_Ever_Seen,
              Sin_Unlocked_Mask => Unlocked, Sin_V_Boost_Mask => Boost, Soul_Trick_Ranks => S.Soul_Trick_Ranks,
              Intolerant_Soul => (S.Next_Round_Soul_Flags and 8) /= 0,
              Next_Round_Blessed => (S.Next_Round_Soul_Flags and 1) /= 0,
              Next_Round_Drunkard => (S.Next_Round_Soul_Flags and 2) /= 0,
              Next_Round_Miser => (S.Next_Round_Soul_Flags and 4) /= 0,
              Max_Hand_Size => Hand_Limit (E), Seals => A.Seal_Mask, Relics => Held,
              Starting_Cards => (if S.Player_Level >= 15 then 2 elsif S.Player_Level >= 6 then 1 else 0),
              Party_Count => Integer (E.PvP.Party_Count),
              PvP_Femme_Controlled => E.PvP.Connected_Mask /= 0 or E.Reverse_Boss_Active or E.Run_Kind = 6,
              Ai_Personality => (if E.Run_Kind = 2 then Natural (E.Daily_AI)
                                 elsif S.Mode = Classic_101 and E.Run_Kind = 0 then 0
                                 else Natural (S.Ai_Personality)),
              Ascension_Level => (if E.Run_Kind = 3 then Natural (S.Active_Ascension) else 0),
              Mutator_Mask => (if E.Run_Kind = 2 then E.Daily_Mutators
                               elsif E.Run_Kind = 3 then S.Mutator_Mask else 0),
              Reverse_Boss_Mode => E.Reverse_Boss_Active,
              Dual_Rules_Always => E.Run_Kind = 4 and E.Endless_Round >= 4,
              Endless_Mode => E.Run_Kind = 4, Endless_Round => Natural (E.Endless_Round), Puzzle_Legacy_Tax => False);
      if E.Run_Kind in 2 | 3 then
         Challenges.Apply_Run_Modifiers (Cfg, U8 (Cfg.Ascension_Level), Cfg.Mutator_Mask);
      end if;
      return Cfg;
   end Configuration;

   procedure Reset_Ending_Playback (E : in out Engine_State) is
   begin
      E.Selected_Ending := 0;
      E.Ending_Page := (others => <>);
      E.Ending_Page_Idx := 0;
      E.Ending_Ticks_Left := 0;
      E.Ending_Sfx_Pulse := 0;
      E.Ending_Bgm_Stem := 0;
      E.Ending_Fade := 0;
      E.Ending_Return_Stem := 0;
      E.Trick_Sfx_Pulse := 0;
   end Reset_Ending_Playback;

   procedure Enter_Ending_Page (E : in out Engine_State; Page_Index : Unsigned_16) is
      P : constant Pak.Ending_Page := Pak.Read_Ending_Page (E.Pak, E.Endings, Page_Index);
   begin
      E.Ending_Page := P;
      E.Ending_Page_Idx := Page_Index;
      E.Ending_Ticks_Left := U32 (P.Ticks);
      E.Ending_Sfx_Pulse := P.Sfx_Id;
      E.Ending_Fade := 0;
      if P.Bgm_Id = 16#FFFF# then
         E.Ending_Bgm_Stem := 0;
      elsif P.Bgm_Id /= 0 then
         E.Ending_Bgm_Stem := Pak.Ending_Bgm_Base + U32 (P.Bgm_Id);
      end if;
   end Enter_Ending_Page;

   procedure Start_Ending_Scene (E : in out Engine_State; Ending_Num : U8) is
   begin
      if E.Endings.Count = 11 and then Ending_Num in 1 .. 11 then
         E.Ending_Bgm_Stem := 0;
         Enter_Ending_Page (E, E.Endings.Headers (Natural (Ending_Num)).First_Page);
      else
         E.Ending_Page := (others => <>);
         E.Ending_Page_Idx := 0;
         E.Ending_Ticks_Left := 0;
         E.Ending_Bgm_Stem := 0;
      end if;
   end Start_Ending_Scene;

   procedure Restore (E : in out Engine_State; Valid : out Boolean) is
      B renames E.Bar3D;
      S renames E.Save;
      A renames S.Active;
   begin
      RNG.Set_Stream_Words (E.RNG, RNG.Stream_Bottles, A.Bottles, Valid);
      if not Valid then return; end if;
      Bar3D.Init (B);
      B.Earned_Souls_Mask := S.Earned_Souls_Bitset;
      B.Earned_Cursed_Count := S.Earned_Cursed_Count;
      B.Earned_Lost_Tier := S.Earned_Lost_Tier;
      B.Earned_Candles := S.Earned_Candles;
      B.Earned_Virtue_Count := S.Earned_Virtue_Count;
      B.Active_Cursed_Count := A.Cursed_Count;
      B.Active_Lost_Tier := A.Lost_Tier;
      B.Active_Candles := A.Candles_Left;
      B.Active_Virtue_Count := A.Virtue_Count;
      B.One_Night_Room_Visits := A.Room_Visits;
      B.Triptych_Progress := A.Triptych_Progress;
      B.One_Drink_Chat_Buff := A.Chat_Buff;
      B.Darling_Died_Unlocked := S.Darling_Died_Unlocked;
      B.Room_Door_Unlocked := A.Room_Visits > 0 or A.Location = Loc_Room
        or (A.Story_Stage in 3 .. 4 and (A.Key_Flags and 2) /= 0);
      Sync_Bar_Extra_Spots (E);
      if E.Extra_Soul_Offer_Open then
         if E.Pause_Page = Menu_Search_Offer then E.Pause_Page := Menu_Closed; end if;
         E.Soul_Playback := Soul_Inactive;
         Clear_Extra_Soul_Offer (E);
      end if;
      Visit (E, A.Location);
      if not E.Search_Preview then E.Search := Search_Reference.Read_Stored (A.Stored_Search); end if;
      Reset_Ending_Playback (E);
      E.Match := (Config => Configuration (E), Bag => A.Bag, Coins => S.Persistent_Coins,
                  Player_Intox => (if E.Search.Enabled then E.Search.Alcohol else 0), others => <>);
      E.Match.Player_Max := Effective_Player_Max (E.Match.Config);
   end Restore;

   procedure Read_Prologue_Row (E : in out Engine_State; Row : U8) is
   begin
      E.Prologue_Row := Row;
      E.Prologue_Page := Pak.Read_Prologue_Page (E.Pak, E.Prologue, Row);
      E.Prologue_Reveal_Left := E.Prologue_Page.Reveal_Ticks;
      E.Prologue_Sounds := E.Prologue_Page.Sounds;
      if E.Prologue_Walk.Enabled and then Row = E.Prologue_Walk.Wave_Row then
         E.Prologue_Wave_Left := E.Prologue_Walk.Wave_Ticks;
      end if;
      E.Prologue_Fade_Start := E.Prologue_Blackout;
      E.Prologue_Fade_Left := E.Prologue_Page.Fade_Ticks;
      if E.Prologue_Fade_Left = 0 then E.Prologue_Blackout := E.Prologue_Page.Blackout; end if;
      E.Reaction_Voice_Id := (if E.Prologue_Page.Voice then 128 + E.Prologue_Page.Line else 0);
   end Read_Prologue_Row;

   procedure Start_Prologue (E : in out Engine_State; Second, Replay : Boolean) is
   begin
      E.Scene := Scene_Prologue;
      E.Prologue_Replay := Replay;
      E.Prologue_Blackout := 0;
      E.Prologue_End := (if Second or (Replay and not E.Prologue_Walk.Enabled)
                         then E.Prologue.Total else E.Prologue.First_End);
      if not Second and then E.Prologue_Walk.Enabled then
         if Replay then E.Prologue_Replay_View := E.Bar3D; end if;
         E.Bar3D.Location := Loc_Bar;
         E.Bar3D.Pos_X := E.Prologue_Walk.X;
         E.Bar3D.Pos_Y := E.Prologue_Walk.Y;
         E.Bar3D.Pos_Z := E.Prologue_Walk.Z;
         E.Bar3D.Yaw_Rad := E.Prologue_Walk.Yaw;
         E.Bar3D.Pitch_Rad := E.Prologue_Walk.Pitch;
         E.Prologue_Wave_Left := 0;
      end if;
      Read_Prologue_Row (E, (if Second then E.Prologue.First_End + 1 else 1));
   end Start_Prologue;

   procedure Start (E : in out Engine_State) is
   begin
      Reset_Ending_Playback (E);
      E.First_Win_Active := False;
      E.First_Win_Closing := False;
      E.First_Win_Outro := False;
      E.First_Win_Fade_Left := 0;
      E.First_Win_Row := 0;
      E.First_Win_Delay := 0;
      E.First_Win_Page := (others => <>);
      E.Bad_End_Pending_Choice := False;
      E.Rule_Modal_Pending := False;
      if E.Run_Kind = 0 and then E.Prologue_Next = 2 and then E.Prologue.Total > 0 then
         E.Prologue_Next := 0;
         Start_Prologue (E, Second => True, Replay => False);
         return;
      end if;
      Sync (E);
      E.Prev_Player_Level := U8 (E.Save.Player_Level);
      E.Prev_Max_Intox := U8 (Natural'Min (255, Base_Max (E)));
      E.Prev_Hand_Limit := U8 (Hand_Limit (E));
      E.Prev_Candles := U8 (E.Save.Earned_Candles);
      Match.Begin_Match (E.Match, Configuration (E), E.RNG);
      E.Vfx_Kind := 0;
      E.Vfx_Slot := 255;
      E.Vfx_Tick := 0;
      E.Vfx_Duration := 0;
      E.Cutin_Kind := 0;
      E.Cutin_Tick := 0;
      E.Cutin_Duration := 0;
      E.Cutin_Sfx_Pulse := 0;
      E.Cutin_Pulse_Seq := 0;
      E.Last_Rules := E.Match.Active_Rules;
      E.Last_Rule_Roll_Serial := E.Match.Rule_Roll_Serial;
      if E.Save.Mode = Reflux_Extended and E.Save.Active.Bag.Remaining > 0 then
         E.Match.Bag := E.Save.Active.Bag;
      end if;
      E.Bar3D.One_Drink_Chat_Buff := False;
      E.PvP.Active_Bluff_Emote := Bluff_None;
      E.PvP.Bluff_Tokens := 1;
      E.PvP.Clock_Active := False;
      E.Mirror_Open := False;
      E.Scene := Scene_Tabletop;
      E.Prev_Match_Clip := 0;
      E.Prev_Femme_Drink := 0;
      E.Overkill_Pending_Ms := 0;
      E.Video_Timer_Ms := 0;
      E.One_Shot_Clip := 0;
      E.Femme_Reaction_Left := 0;
      E.Femme_Result_Clip := 0;
      E.Femme_Result_Sound_Pending := False;
      E.Victory := (others => <>);
      E.Ui_Cursor := 0;
      E.Turn_Clock_Ms := (if E.Run_Kind not in 0 | 3 | 4 then 0 else Natural (E.Save.Speed_Clock_Sec) * 1000);
      E.Turn_Clock_Sub := 0;
      E.Prev_Hover_Slot := 0;
      E.Prev_Match_Phase := E.Match.Phase;
   end Start;

   procedure Start_V2_Run (E : in out Engine_State; Kind : U8) is
      S renames E.Save;
   begin
      Leave_V2_Run (E);
      Sync (E);
      E.Story_Mode := S.Mode;
      E.Story_Active := S.Active;
      E.Story_Coins := S.Persistent_Coins;
      E.Story_Next_Round_Flags := S.Next_Round_Soul_Flags;
      E.Story_RNG := E.RNG;
      E.Has_Story_Backup := True;
      E.Pitstop_Return_Pending := False;
      E.Run_Kind := Kind;
      E.Run_Wins := 0;
      E.Run_Overkills := 0;
      E.Run_Turns := 0;
      E.Run_Score := 0;
      E.Run_Grade := 0;
      E.Receipt_Code := [others => Character'Val (0)];
      E.Puzzle_Status := 0;
      E.Puzzle_Hint_Open := False;
      E.Endless_Round := (if Kind = 4 then 1 else 0);
      E.Reverse_Boss_Active := Kind = 5;
      E.Pass_Play_Turn := (if Kind = 6 then 3 else 0);
      E.Challenger_Timer := 0;
      Clear_Extra_Soul_Offer (E);
      Visit (E, E.Bar3D.Location);
      E.V2_Menu_Back := Menu_Closed;
      E.Opening_Left := 0;
      if Kind = 1 then
         Reset_Ending_Playback (E);
         E.RNG.Mode := Reflux_Extended;
         Puzzles.Load_Puzzle (Integer (E.Puzzle_Idx), E.Match, E.RNG);
         E.Last_Rules := E.Match.Active_Rules;
         E.Last_Rule_Roll_Serial := E.Match.Rule_Roll_Serial;
         E.Prev_Match_Clip := 0;
         E.Prev_Femme_Drink := 0;
         E.Scene := Scene_Tabletop;
      else
         S.Mode := Reflux_Extended;
         E.RNG.Mode := S.Mode;
         if Kind in 2 .. 4 then
            S.Active.Story_Stage := 6;
            S.Active.Round_Index := 0;
         end if;
         if Kind = 2 then
            Challenges.Derive_Daily (E.Daily_Ymd, E.Daily_Seed, E.Daily_Mutators, E.Daily_AI, E.Daily_Relic);
            RNG.Init (E.RNG, E.Daily_Seed, Reflux_Extended);
            S.Persistent_Coins := 100;
            E.Match.Coins := 100;
            S.Active.Candles_Left := 2;
            E.Bar3D.Active_Candles := 2;
            S.Active.Relics := [Seals.Relic_Id'Enum_Rep (E.Daily_Relic), 0, 0];
            S.Active.Bag := (others => <>);
            E.Match.Bag := (others => <>);
            S.Next_Round_Soul_Flags := 0;
         end if;
         if (Kind = 2 and then (E.Daily_Mutators and Challenges.Mut_High_Roller) /= 0)
           or else (Kind = 3 and then (S.Mutator_Mask and Challenges.Mut_High_Roller) /= 0)
         then
            S.Persistent_Coins := Coin_Balance'Min (Coin_Balance'Last, S.Persistent_Coins + 150);
            E.Match.Coins := S.Persistent_Coins;
         end if;
         Start (E);
      end if;
      Sync_Bar_Extra_Spots (E);
      E.Turn_Clock_Ms := (if E.Run_Kind not in 0 | 3 | 4 then 0 else Natural (S.Speed_Clock_Sec) * 1000);
      E.Turn_Clock_Sub := 0;
      E.Prev_Hover_Slot := 0;
      E.Prev_Match_Phase := E.Match.Phase;
   end Start_V2_Run;

   -- Keep this order in sync with enum rfx_v2_command (which starts at 1).
   type V2_Command is
     (Open_Menu, Set_Date, Start_Puzzle, Reset_Puzzle, Toggle_Hint, Start_Daily,
      Start_Custom, Start_Endless, Start_Reverse_Boss, Start_Pass_Play, Buy_Relic,
      Reroll_Shop, Set_Shader, Set_AI, Set_Ascension, Toggle_Mutator, Set_Clock,
      Pitstop_Choice, Pass_Play_Ready, Reverse_Rule_Pick, Reverse_Glass_Pick, Reverse_Bluff);
   Clock_Options : constant array (Natural range 0 .. 5) of U8 := [0, 8, 12, 15, 20, 30];

   procedure Set_V2_Menu (E : in out Engine_State; Page, Back : Menu_Page) is
   begin
      E.Pause_Page := Page;
      E.V2_Menu_Back := Back;
      E.Pause_Cursor := 0;
   end Set_V2_Menu;

   function Apply_V2_Action (E : in out Engine_State; Cmd : V2_Command;
                             Arg0 : U8 := 0; Arg2 : U32 := 0) return U8 is
      S renames E.Save;
      M renames E.Match;
      Accepted : Boolean;
   begin
      case Cmd is
         when Open_Menu =>
            if Arg0 = 0 then
               Set_V2_Menu (E, Menu_Closed, Menu_Closed);
               if E.Pitstop_Return_Pending then
                  E.Pitstop_Return_Pending := False;
                  Start (E);
               end if;
            elsif Arg0 in Menu_Page'Pos (V2_Menu_Page'First) .. Menu_Page'Pos (V2_Menu_Page'Last) then
               Set_V2_Menu (E, Menu_Page'Val (Arg0),
                            (if E.Pause_Page in V2_Menu_Page then E.V2_Menu_Back else E.Pause_Page));
            else
               return Invalid_Argument;
            end if;
         when Set_Date =>
            E.Daily_Ymd := Arg2;
         when Start_Puzzle =>
            if Arg0 not in 1 .. U8 (Puzzles.Puzzle_Count) then return Invalid_Argument; end if;
            E.Puzzle_Idx := Arg0;
            Start_V2_Run (E, 1);
         when Reset_Puzzle =>
            if E.Run_Kind /= 1 then return Not_Ready; end if;
            Start_V2_Run (E, 1);
         when Toggle_Hint =>
            if E.Run_Kind /= 1 then return Not_Ready; end if;
            E.Puzzle_Hint_Open := not E.Puzzle_Hint_Open;
         when Start_Daily        => Start_V2_Run (E, 2);
         when Start_Custom       => Start_V2_Run (E, 3);
         when Start_Endless      => Start_V2_Run (E, 4);
         when Start_Reverse_Boss => Start_V2_Run (E, 5);
         when Start_Pass_Play    => Start_V2_Run (E, 6);
         when Buy_Relic =>
            return Apply_Relic_Buy (E, Arg0);
         when Reroll_Shop =>
            if E.Run_Kind = 2 then return Not_Ready; end if;
            declare
               Price : constant := 25;
               Coins : constant Coin_Balance := (if E.Run_Kind = 1 then S.Persistent_Coins else M.Coins);
            begin
               if Coins < Price then return Not_Ready; end if;
               S.Persistent_Coins := Coins - Price;
               if E.Run_Kind /= 1 then M.Coins := S.Persistent_Coins; end if;
            end;
            S.Shop_Seed_Offset := S.Shop_Seed_Offset + 1;
            Refresh_Shop (E);
            Bump_Save_Revision (E);
         when Set_Shader =>
            if Arg0 > 4 then return Invalid_Argument; end if;
            if Arg0 /= 0 and then
              (Challenges.Unlocked_Shader_Mask (S.Trophies_Mask) and Shift_Left (U8'(1), Natural (Arg0))) = 0
            then
               return Not_Ready;
            end if;
            Set_Shader_Mode (E, Arg0);
         when Set_AI =>
            if Arg0 > 3 then return Invalid_Argument; end if;
            S.Ai_Personality := Arg0;
            Bump_Save_Revision (E);
         when Set_Ascension =>
            if Arg0 > 10 or else Arg0 > S.Ascension_Unlocked then return Invalid_Argument; end if;
            S.Active_Ascension := Arg0;
            Bump_Save_Revision (E);
         when Toggle_Mutator =>
            if Arg0 > 7 then return Invalid_Argument; end if;
            S.Mutator_Mask := S.Mutator_Mask xor Shift_Left (U16'(1), Natural (Arg0));
            Bump_Save_Revision (E);
         when Set_Clock =>
            if not (for some Option of Clock_Options => Option = Arg0) then return Invalid_Argument; end if;
            S.Speed_Clock_Sec := Arg0;
            Bump_Save_Revision (E);
         when Pitstop_Choice =>
            if not E.Restroom_Pitstop_Open then return Not_Ready; end if;
            if Arg0 not in 1 .. 3 then return Invalid_Argument; end if;
            E.Restroom_Pitstop_Open := False;
            case Arg0 is
               when 1 =>
                  E.Bar3D.Active_Candles := Candle_Count'Min (Candle_Count'Last, E.Bar3D.Active_Candles + 1);
                  Start (E);
               when 2 =>
                  M.Coins := Coin_Balance'Min (Coin_Balance'Last, M.Coins + 60);
                  Start (E);
               when others =>
                  E.Pitstop_Return_Pending := True;
                  Set_V2_Menu (E, Menu_Relic_Shop, Menu_Closed);
            end case;
            Bump_Save_Revision (E);
         when Pass_Play_Ready =>
            if E.Pass_Play_Turn = 1 then E.Pass_Play_Turn := 2;
            elsif E.Pass_Play_Turn = 3 then E.Pass_Play_Turn := 0;
            end if;
         when Reverse_Rule_Pick =>
            if Arg0 not in 1 .. 3 then return Invalid_Argument; end if;
            Match.Apply_PvP_Rule_Choice (M, Natural (Arg0), E.RNG, Accepted);
            if not Accepted then return Invalid_Data; end if;
         when Reverse_Glass_Pick =>
            if Arg0 not in 1 .. 5 then return Invalid_Argument; end if;
            Match.Apply_PvP_Glass_Choice (M, Natural (Arg0), Accepted);
            if not Accepted then return Invalid_Data; end if;
            Match.Step_Femme_Turn (M, E.RNG, E.Hand_Timing.Strong_Min);
         when Reverse_Bluff =>
            if Arg0 not in 1 .. 4 then return Invalid_Argument; end if;
            E.PvP.Active_Bluff_Emote := Bluff_Emote'Val (Arg0);
      end case;
      return OK;
   end Apply_V2_Action;

   procedure Try_V2_Action (E : in out Engine_State; Cmd : V2_Command; Arg0 : U8 := 0) is
   begin
      if Apply_V2_Action (E, Cmd, Arg0) /= OK then E.Sfx_Event_Mask := E.Sfx_Event_Mask or 4; end if;
   end Try_V2_Action;

   procedure Skip_Prologue (E : in out Engine_State) is
   begin
      if E.Prologue_End = E.Prologue.First_End and then E.Prologue_Walk.Enabled then
         E.Scene := Scene_Prologue_Walk;
         E.Prologue_Walk_Hint := True;
         E.Prologue_Next := 0;
         E.Prologue_Blackout := 0;
      elsif E.Prologue_Replay then
         if E.Prologue_Walk.Enabled then E.Bar3D := E.Prologue_Replay_View; end if;
         E.Scene := Scene_Title;
         E.Ui_Cursor := 0;
      elsif E.Prologue_End = E.Prologue.First_End then
         E.Prologue_Next := 2;
         Visit (E, E.Bar3D.Location);
      else
         Start (E);
      end if;
   end Skip_Prologue;

   function Init (Arena : System.Address; Arena_Bytes : Size_T;
                  Ruleset_Mode : Unsigned_8; Seed : Unsigned_64;
                  Save_Bytes : System.Address; Save_Length : Size_T) return Unsigned_8 is
      Valid : Boolean;
      E : Engine_State with Import, Address => Arena;
      Raw : Bytes (1 .. Engine_State'Size / 8) with Import, Address => Arena;
   begin
      if Arena = System.Null_Address or else Arena_Bytes < Size_T (Engine_State'Size / 8)
        or else To_Integer (Arena) mod Engine_State'Alignment /= 0
        or else Ruleset_Mode > 1 or else
          Save_Length /= (if Save_Bytes = System.Null_Address then 0 else Save.Save_Blob'Length)
      then
         return Invalid_Argument;
      end if;
      Engine_Addr := System.Null_Address;
      for Byte of Raw loop Byte := 0; end loop;
      E.Save_Revision := 1;
      E.Puzzle_Idx := 1;
      E.Daily_Ymd := 20261224;
      E.Prev_Match_Phase := Phase_Lineup_And_Change;
      E.Bar_Stem := 1;
      E.Camera_Speed := 1;
      E.Walking_Speed := 1;
      E.Master_Volume := 100;
      E.Bgm_Volume := 100;
      E.Sfx_Volume := 100;
      E.Voice_Volume := 100;
      E.Bloom_Enabled := True;
      E.Rumble_Enabled := True;
      E.Fresh_Starter := Save_Bytes = System.Null_Address;
      E.Reference_Eligible := E.Fresh_Starter;
      E.Prologue_Next := (if E.Fresh_Starter then 1 else 0);
      Save.Init_Fresh (E.Save, OpenReflux.Ruleset_Mode'Val (Ruleset_Mode));
      if Save_Bytes /= System.Null_Address then
         declare
            Blob : Save.Save_Blob with Import, Address => Save_Bytes;
         begin
            Save.Decode_Save (Blob, E.Save, Valid);
            if not Valid then return Invalid_Data; end if;
         end;
      end if;
      RNG.Init (E.RNG, Seed, E.Save.Mode);
      E.PvP := (PIN => Natural (Seed mod 10_000), Salt => U32 (Seed and 16#FFFF_FFFF#),
                others => <>);
      if Save_Bytes = System.Null_Address then
         RNG.Get_Stream_Words (E.RNG, RNG.Stream_Bottles, E.Save.Active.Bottles);
         RNG.Init_Card_Bag (E.RNG, E.Save.Active.Bag);
      end if;
      Restore (E, Valid);
      if not Valid then return Invalid_Data; end if;
      if E.Save.Daily_Last_Ymd /= 0 then E.Daily_Ymd := E.Save.Daily_Last_Ymd; end if;
      Refresh_Shop (E);
      if Save_Bytes = System.Null_Address then Capture (E, Save.Lv1_Fresh_Start); end if;
      if E.Bar3D.Location /= Loc_Restroom_Overkill_Pending then E.Scene := Scene_Title; end if;
      E.Initialized := True;
      Engine_Addr := Arena;
      return OK;
   end Init;

   function Read_Search_Catalog (State : Pak.Pak_State; Base : System.Address) return Search_Draw.Catalog is
      Found : Boolean;
      Offset, Length : U64;
      Param0, Param1 : U32;
   begin
      Pak.Lookup_Asset (State, 45, 0, Found, Offset, Length, Param0, Param1);
      if not Found or else Param0 /= 0 or else Param1 /= 0 or else
        Length not in Search_Draw.Minimum_Size .. Search_Draw.Maximum_Size
      then
         return Search_Draw.Read ([]);
      end if;
      declare
         Data : Search_Reference.Bytes (1 .. Natural (Length))
           with Import, Address => Base + Storage_Offset (Offset);
      begin
         return Search_Draw.Read (Data);
      end;
   end Read_Search_Catalog;

   function Read_Furniture (State : Pak.Pak_State; Base : System.Address)
                           return Bar3D.Furniture_Bounds is
      -- Mesh slots 8..10 contain world-space props. Color textures are slots 16..18.
      -- The packed vertex has XYZ, normal and two sets of UVs.
      type Mesh_Vertex is array (0 .. 9) of C_Float with Size => 320;
      type Vertices is array (Positive range <>) of Mesh_Vertex;
      Bounds : Bar3D.Furniture_Bounds := [others => (others => <>)];
      Has_Mesh, Has_Texture : Boolean;
      Offset, Length : U64;
      Vertex_Count, Index_Count : U32;
      Unused_Offset, Unused_Length : U64;
      Unused_Width, Unused_Height : U32;
   begin
      for I in Bounds'Range loop
         Pak.Lookup_Asset (State, 3, 8 + U32 (I), Has_Mesh, Offset, Length, Vertex_Count, Index_Count);
         Pak.Lookup_Asset (State, 2, 16 + U32 (I), Has_Texture, Unused_Offset, Unused_Length,
                           Unused_Width, Unused_Height);
         if Has_Mesh and then Has_Texture and then Vertex_Count in 1 .. 65_536
           and then Length = 8 + U64 (Vertex_Count) * 40 + U64 (Index_Count) * 2
         then
            declare
               Data : Vertices (1 .. Natural (Vertex_Count))
                 with Import, Address => Base + Storage_Offset (Offset) + 8;
               Prop : Bar3D.Obstacle := (8.0, -8.0, 8.0, -8.0);
            begin
               for V of Data loop
                  declare
                     X : constant Float := Float (V (0));
                     Z : constant Float := Float (V (2));
                  begin
                     if X in -8.0 .. 8.0 and Z in -8.0 .. 8.0 then
                        Prop.Min_X := Float'Min (Prop.Min_X, X);
                        Prop.Max_X := Float'Max (Prop.Max_X, X);
                        Prop.Min_Z := Float'Min (Prop.Min_Z, Z);
                        Prop.Max_Z := Float'Max (Prop.Max_Z, Z);
                     end if;
                  end;
               end loop;
               Bounds (I) := Prop;
            end;
         end if;
      end loop;
      return Bounds;
   end Read_Furniture;

   procedure Read_Rabbit_Markers (State : Pak.Pak_State; Base : System.Address;
                                  Navigation : in out Bar3D.Bar_Navigation) is
      Found : Boolean;
      Offset, Length : U64;
      W, H : U32;
   begin
      Pak.Lookup_Asset (State, 35, 0, Found, Offset, Length, W, H);
      if not Found or else W /= 256 or else H /= 512 or else Length /= 248 + U64 (W) * U64 (H) then
         return;
      end if;
      declare
         Address : constant System.Address := Base + Storage_Offset (Offset);
         type Header_Words is array (0 .. 1) of U32 with Component_Size => 32;
         Header : Header_Words with Import, Address => Address;
         type Float_Rows is array (0 .. 47) of C_Float with Component_Size => 32;
         Coordinates : Float_Rows with Import, Address => Address + 56;
         Rabbits : Bar3D.Rabbit_Markers;
      begin
         if Header (0) /= 16#31435242# or else Header (1) /= 16#9F# then return; end if;
         for Spot in Bar3D.Bunny_Spot_Index loop
            if not (Coordinates (6 * Spot) in -16.0 .. 16.0 and
                    Coordinates (6 * Spot + 2) in -16.0 .. 16.0)
            then
               return;
            end if;
            Rabbits (Spot) := (Float (Coordinates (6 * Spot)), Float (Coordinates (6 * Spot + 2)));
         end loop;
         Navigation.Rabbits := Rabbits;
         Navigation.Rabbit_Mask := Unsigned_8 (Header (1));
      end;
   end Read_Rabbit_Markers;

   function Read_Bar_Navigation (State : Pak.Pak_State; Base : System.Address) return Bar3D.Bar_Navigation is
      Found : Boolean;
      Offset, Length : U64;
      W, H : U32;
      Header_Bytes : U64;
   begin
      Pak.Lookup_Asset (State, 16, 0, Found, Offset, Length, W, H);
      if not Found or else W not in 1 .. 192 or else H not in 1 .. 112 then
         return (others => <>);
      end if;
      if Length = 72 + U64 (W) * U64 (H) then
         Header_Bytes := 72;
      elsif Length = 84 + U64 (W) * U64 (H) then
         Header_Bytes := 84;
      else
         return (others => <>);
      end if;
      declare
         Address : constant System.Address := Base + Storage_Offset (Offset);
         type Dimensions is array (0 .. 2) of U32 with Component_Size => 32;
         Meta : Dimensions with Import, Address => Address;
         type Coordinates is array (0 .. 14) of C_Float with Component_Size => 32;
         Values : Coordinates with Import, Address => Address + 12;
         Navigation : Bar3D.Bar_Navigation;
      begin
         if Meta (0) /= (if Header_Bytes = 84 then 16#32564E42# else 16#31564E42#)
           or else Meta (1) /= W or else Meta (2) /= H
           or else not (Values (2) in 0.05 .. 0.25)
         then
            return Navigation;
         end if;
         for I in Values'Range loop
            if not (Values (I) in -16.0 .. 16.0) then
               return Navigation;
            end if;
         end loop;
         if Header_Bytes = 84 then
            declare
               type Camera_Values is array (0 .. 2) of C_Float with Component_Size => 32;
               Camera : Camera_Values with Import, Address => Address + 72;
            begin
               if not (Camera (0) in 0.2 .. 6.0 and Camera (1) in 0.9 .. 2.5 and Camera (2) in 35.0 .. 120.0) then
                  return Navigation;
               end if;
               Navigation.Walk_Speed := Float (Camera (0));
               Navigation.Eye_Height := Float (Camera (1));
            end;
         end if;
         Navigation.Cells := Address + Storage_Offset (Header_Bytes);
         Navigation.Width := Natural (W);
         Navigation.Height := Natural (H);
         Navigation.Cell_Size := Float (Values (2));
         Navigation.Origin := (Float (Values (0)), Float (Values (1)));
         for Zone in Bar3D.Bar_Zone loop
            declare
               I : constant Natural := 3 + 2 * Bar3D.Zone_Id'Pos (Zone);
            begin
               Navigation.Markers (Zone) := (Float (Values (I)), Float (Values (I + 1)));
            end;
         end loop;
         Read_Rabbit_Markers (State, Base, Navigation);
         return Navigation;
      end;
   end Read_Bar_Navigation;


   function Has_Texture_Range (State : Pak.Pak_State; First, Last : U32) return Boolean is
      Found : Boolean;
      Offset, Length : U64;
      Width, Height : U32;
   begin
      for Id in First .. Last loop
         Pak.Lookup_Asset (State, 2, Id, Found, Offset, Length, Width, Height);
         if not Found or else Width = 0 or else Height = 0 then return False; end if;
      end loop;
      return True;
   end Has_Texture_Range;

   function Mount_Pak (View_Ptr : System.Address) return Unsigned_8 is
      View : Mmap_View with Import, Address => View_Ptr;
   begin
      if not Ready then return Not_Ready; end if;
      if View_Ptr = System.Null_Address or else View.Base_Ptr = System.Null_Address then
         return Invalid_Argument;
      end if;
      declare
         E renames Pointers.To_Pointer (Engine_Addr).all;
         Cue : Pak.Video_Cue;
         Has_Cue, Has_Sound : Boolean;
         Offset, Length : U64;
         Rate, Channels : U32;
      begin
         Pak.Mount (E.Pak, View.Base_Ptr, U64 (View.Byte_Length), E.Pak_Mounted);
         E.Opening_Length := 0;
         E.Opening_Left := 0;
         E.Title_Stem := 0;
         E.Bar_Stem := 1;
         E.Loss_Stem := 0;
         E.Furniture := [others => (others => <>)];
         E.Navigation := (others => <>);
         E.Has_Player_Drink := False;
         E.Has_Ui_Extras := False;
         E.Has_Player_Toast := False;
         E.Has_Round_Results := False;
         E.Player_Hand_Left := 0;
         E.Hand_Timing := Pak.Read_Hand_Timing (E.Pak);
         E.Soul_Media := Pak.Read_Soul_Acquisition (E.Pak);
         E.Search_Catalog := Read_Search_Catalog (E.Pak, View.Base_Ptr);
         E.Paintings := Pak.Read_Paintings (E.Pak);
         E.Keys := Pak.Read_Bar_Keys (E.Pak);
         E.Key_Media := Pak.Read_Key_Prayers (E.Pak);
         E.Key_Reveal := Pak.Read_Key_Reveal (E.Pak);
         E.Key_Followup := Pak.Read_Key_Talk (E.Pak);
         E.Soul_Playback := Soul_Inactive;
         E.Soul_Sounds := 0;
         if E.Extra_Soul_Offer_Open then
            if E.Pause_Page = Menu_Search_Offer then E.Pause_Page := Menu_Closed; end if;
            Clear_Extra_Soul_Offer (E);
         end if;
         E.Player_Levels := Pak.Read_Player_Levels (E.Pak);
         if E.Scene = Scene_Title and then E.Fresh_Starter
           and then E.Player_Levels (Player_Lvl'First).Alcohol_Max > 0
         then
            E.Save.Persistent_Coins := 100;
            Bump_Save_Revision (E);
            E.Match.Coins := E.Save.Persistent_Coins;
            E.Fresh_Starter := False;
         end if;
         if E.Scene /= Scene_Tabletop then
            E.Match.Config := Configuration (E);
            E.Match.Player_Max := E.Match.Config.Player_Base_Max;
         end if;
         E.First_Win := Pak.Read_First_Win (E.Pak);
         E.Endings := Pak.Read_Ending_Catalog (E.Pak);
         E.Prologue := Pak.Read_Prologue (E.Pak);
         E.Prologue_Walk := Pak.Read_Prologue_Walk (E.Pak);
         if E.Prologue_Walk.Wave_Row > E.Prologue.First_End then
            E.Prologue_Walk.Enabled := False;
         end if;
         if E.Pak_Mounted then
            E.Has_Player_Drink := Has_Texture_Range (E.Pak, Drink_First_Texture,
                                                     Drink_First_Texture + Drink_Frames - 1);
            Pak.Lookup_Cue (E.Pak, 0, 6, Has_Cue, Cue);
            E.Has_Player_Toast := Has_Cue and then Has_Texture_Range
              (E.Pak, Hold_Texture, Toast_First_Texture + Toast_Frames - 1);
            E.Furniture := Read_Furniture (E.Pak, View.Base_Ptr);
            E.Navigation := Read_Bar_Navigation (E.Pak, View.Base_Ptr);
            Pak.Lookup_Asset (E.Pak, 19, 0, E.Has_Round_Results, Offset, Length, Rate, Channels);
            Pak.Lookup_Asset (E.Pak, 59, 0, E.Has_Ui_Extras, Offset, Length, Rate, Channels);
            Pak.Lookup_Cue (E.Pak, 1, 101, Has_Cue, Cue);
            Pak.Lookup_Asset (E.Pak, 4, Opening_Stem, Has_Sound, Offset, Length, Rate, Channels);
            if Has_Cue and Has_Sound and Cue.End_PTS > Cue.Start_PTS then
               E.Opening_Length := (Cue.End_PTS - Cue.Start_PTS) / 16_667 + 1;
               if E.Scene = Scene_Title then E.Opening_Left := E.Opening_Length; end if;
            end if;
            Pak.Lookup_Asset (E.Pak, 4, Original_Title_Stem, Has_Sound, Offset, Length, Rate, Channels);
            if Has_Sound then E.Title_Stem := Original_Title_Stem; end if;
            Pak.Lookup_Asset (E.Pak, 4, Original_Bar_Stem, Has_Sound, Offset, Length, Rate, Channels);
            if Has_Sound then E.Bar_Stem := Original_Bar_Stem; end if;
            Pak.Lookup_Asset (E.Pak, 4, Original_Loss_Stem, Has_Sound, Offset, Length, Rate, Channels);
            if Has_Sound then E.Loss_Stem := Original_Loss_Stem; end if;
         end if;
         return (if E.Pak_Mounted then OK else Invalid_Data);
      end;
   end Mount_Pak;

   function Apply_Pvp_Cmd (Cmd_Ptr : System.Address) return Unsigned_8 is
      C : Pvp_Cmd with Import, Address => Cmd_Ptr;
      Accepted : Boolean;
   begin
      if not Ready then return Not_Ready; end if;
      if Pointers.To_Pointer (Engine_Addr).Search_Preview then return Invalid_Argument; end if;
      if Cmd_Ptr = System.Null_Address or else C.Seat_Id not in PvP.Seat_Id_Type then
         return Invalid_Argument;
      end if;
      declare
         E renames Pointers.To_Pointer (Engine_Addr).all;
      begin
         PvP.Apply_Cmd (E.PvP, E.Match, E.RNG, C.Seat_Id,
                        (C.Msg_Type, C.Arg_Primary, C.Arg_Secondary, C.Session_Token), Accepted);
         if Accepted and C.Msg_Type = 1 then
            E.Match.Config.PvP_Femme_Controlled := True;
         elsif Accepted and then C.Msg_Type = 5 and then E.PvP.Connected_Mask = 0 then
            E.Match.Config.PvP_Femme_Controlled := False;
         end if;
         return (if Accepted then OK else Invalid_Data);
      end;
   end Apply_Pvp_Cmd;

   function Build_Pvp_Json (Seat_Id : Unsigned_8; Buffer : System.Address;
                            Capacity : Size_T; Out_Length_Ptr : System.Address) return Unsigned_8 is
      Length : Size_T with Import, Address => Out_Length_Ptr;
      N : Natural;
      Valid : Boolean;
   begin
      if Out_Length_Ptr = System.Null_Address then return Invalid_Argument; end if;
      Length := 0;
      if not Ready then return Not_Ready; end if;
      if Seat_Id not in PvP.Seat_Id_Type or else
        (Buffer = System.Null_Address and Capacity /= 0)
      then
         return Invalid_Argument;
      end if;
      declare
         E renames Pointers.To_Pointer (Engine_Addr).all;
      begin
         PvP.Build_PvP_JSON (E.PvP, E.Match, Seat_Id, E.JSON'Address,
                             E.JSON'Last, N, Valid);
         if not Valid then return Not_Ready; end if;
         Length := Size_T (N);
         if Capacity <= Length then return Too_Small; end if;
         E.JSON (N) := 0;
         Copy (Buffer, E.JSON'Address, N + 1);
         return OK;
      end;
   end Build_Pvp_Json;

   function Set_Mirror_Loadout (Cursed, Lost, Candles, Virtue : Unsigned_8) return Unsigned_8 is
      Valid : Boolean;
   begin
      if not Ready then return Not_Ready; end if;
      declare
         E renames Pointers.To_Pointer (Engine_Addr).all;
      begin
         Bar3D.Set_Mirror_Loadout (E.Bar3D, Integer (Cursed), Integer (Lost),
                                   Integer (Candles), Integer (Virtue), Valid);
         if not Valid then return Invalid_Argument; end if;
         Sync (E);
         Bump_Save_Revision (E);
         return OK;
      end;
   end Set_Mirror_Loadout;

   function Query_Save_Revision (Out_Ptr : System.Address) return Unsigned_8 is
      Output : Unsigned_32 with Import, Address => Out_Ptr;
   begin
      if not Ready then return Not_Ready; end if;
      if Out_Ptr = System.Null_Address then return Invalid_Argument; end if;
      Output := Pointers.To_Pointer (Engine_Addr).Save_Revision;
      return OK;
   end Query_Save_Revision;

   function Export_Save (Buffer : System.Address; Capacity : Size_T) return Unsigned_8 is
      Blob : Save.Save_Blob with Import, Address => Buffer;
   begin
      if not Ready then return Not_Ready; end if;
      if Buffer = System.Null_Address then return Invalid_Argument; end if;
      if Capacity < Blob'Length then return Too_Small; end if;
      declare
         E renames Pointers.To_Pointer (Engine_Addr).all;
         S renames E.Save;
      begin
         if E.Has_Story_Backup then
            declare
               Live_Mode : constant Ruleset_Mode := S.Mode;
               Live_Active : constant Save.Run_Snapshot := S.Active;
               Live_Coins : constant Coin_Balance := S.Persistent_Coins;
               Live_Next_Round_Flags : constant U8 := S.Next_Round_Soul_Flags;
            begin
               S.Mode := E.Story_Mode;
               S.Active := E.Story_Active;
               S.Persistent_Coins := E.Story_Coins;
               S.Next_Round_Soul_Flags := E.Story_Next_Round_Flags;
               Save.Encode_Save (E.Save, Blob);
               S.Mode := Live_Mode;
               S.Active := Live_Active;
               S.Persistent_Coins := Live_Coins;
               S.Next_Round_Soul_Flags := Live_Next_Round_Flags;
            end;
         else
            Sync (E);
            Save.Encode_Save (E.Save, Blob);
         end if;
         return OK;
      end;
   end Export_Save;

   function Load_Snapshot (Slot : Unsigned_8) return Unsigned_8 is
      Valid : Boolean;
   begin
      if not Ready then return Not_Ready; end if;
      if Natural (Slot) not in Save.Snapshot_Slot_Index then return Invalid_Argument; end if;
      declare
         E renames Pointers.To_Pointer (Engine_Addr).all;
         Snap renames E.Save.Snapshots (Natural (Slot));
      begin
         if not Snap.Occupied then return Not_Found; end if;
         if (for all Word of Snap.Bottles => Word = 0) then return Invalid_Data; end if;
         Leave_V2_Run (E);
         Save.Restore_Snapshot (E.Save, Natural (Slot), Valid);
         if not Valid then return Not_Found; end if;
         Restore (E, Valid);
         if not Valid then return Invalid_Data; end if;
         Bump_Save_Revision (E);
         E.Last_Snapshot_Slot := Slot;
         return OK;
      end;
   end Load_Snapshot;

   function Resolve_Video_Slice (Cue_Ptr, Slice_Ptr : System.Address) return Unsigned_8 is
      Cue : Video_Cue with Import, Address => Cue_Ptr;
      View : Mmap_View with Import, Address => Slice_Ptr;
      Found : Boolean;
      Length : U64;
   begin
      if Cue_Ptr = System.Null_Address or Slice_Ptr = System.Null_Address then
         return Invalid_Argument;
      end if;
      View := (System.Null_Address, 0);
      if not Ready then return Not_Ready; end if;
      declare
         E renames Pointers.To_Pointer (Engine_Addr).all;
      begin
         if not E.Pak_Mounted then return Not_Ready; end if;
         Pak.Resolve_Cue_By_PTS (E.Pak, Cue.Reel_Id, Cue.Start_Idr_Pts,
                                 Found, View.Base_Ptr, Length);
         if not Found then return Not_Found; end if;
         View.Byte_Length := Size_T (Length);
         return OK;
      end;
   end Resolve_Video_Slice;

   procedure Roll_Extra_Soul_Offers (E : in out Engine_State) is
      S renames E.Save;
      A renames S.Active;
      Min_Stage : constant array (1 .. 7) of Positive := [1, 2, 3, 4, 4, 5, 5];
      Eligible : array (1 .. 8) of U8 := [others => 0];
      Count : Natural := 0;
      Lost_Tier : constant Natural := E.Bar3D.Earned_Lost_Tier;
      Seed : constant U64 := A.Bottles (0) xor (U64 (S.Win_Count) * 16#9E37#);
   begin
      for Id in Min_Stage'Range loop
         if A.Story_Stage >= Min_Stage (Id)
           and then (S.Virtue_Earned_Mask and Shift_Left (U8'(1), Id - 1)) = 0
         then
            Count := Count + 1;
            Eligible (Count) := U8 (Id);
         end if;
      end loop;
      if Lost_Tier < 3 then
         Count := Count + 1;
         Eligible (Count) := U8 (8 + Lost_Tier);
      end if;
      S.Stat_Soul_Offer_Id := (if Count = 0 then 0 else Eligible (1 + Natural (Seed mod U64 (Count))));
      S.Buff_Soul_Offer_Id := 1 + U8 ((A.Bottles (1) xor (U64 (S.Win_Count) * 31)) mod 4);
   end Roll_Extra_Soul_Offers;

   procedure Finish_V2_Run (E : in out Engine_State; Won : Boolean) is
      S renames E.Save;
      Cfg renames E.Match.Config;
   begin
      S.Next_Round_Soul_Flags := 0;
      if E.Run_Kind = 4 and then Won then
         S.Endless_Best_Round := U16'Max (S.Endless_Best_Round, E.Endless_Round);
         if E.Endless_Round < U16'Last then E.Endless_Round := E.Endless_Round + 1; end if;
         E.Restroom_Pitstop_Open := True;
         Visit (E, Loc_Restroom);
         E.Turn_Clock_Ms := 0;
         E.Turn_Clock_Sub := 0;
      elsif E.Run_Kind in 2 | 3 and then Won and then E.Run_Wins < 6 then
         S.Active.Round_Index := E.Run_Wins;
         Start (E);
      else
         if E.Run_Kind in 2 .. 4 then
            Challenges.Compute_Score_And_Grade
              (E.Run_Wins, E.Run_Overkills, S.Persistent_Coins, Cfg.Active_Candles, E.Run_Turns,
               Cfg.Ascension_Level, Challenges.Count_Mutators (Cfg.Mutator_Mask), E.Run_Score, E.Run_Grade);
            Challenges.Format_Receipt (E.Daily_Ymd, E.Run_Score, E.Run_Grade, E.Receipt_Code);
            Challenges.Record_Hall_Of_Fame
              (S, E.Run_Score, E.Run_Grade, U8 (Natural'Min (255, E.Run_Wins)), E.Daily_Ymd);
            if E.Run_Kind = 2 then
               if S.Daily_Last_Ymd = E.Daily_Ymd then
                  S.Daily_Best_Score := U16'Max (S.Daily_Best_Score, E.Run_Score);
               else
                  S.Daily_Best_Score := E.Run_Score;
               end if;
               S.Daily_Last_Ymd := E.Daily_Ymd;
            elsif E.Run_Kind = 3 and then Won and then Cfg.Ascension_Level = Natural (S.Ascension_Unlocked)
              and then S.Ascension_Unlocked < 10
            then
               S.Ascension_Unlocked := S.Ascension_Unlocked + 1;
            end if;
         end if;
         Leave_V2_Run (E);
         Visit (E, E.Bar3D.Location);
         E.Scene := Scene_Title;
      end if;
      Challenges.Evaluate_Trophies (S);
      Sync_Bar_Extra_Spots (E);
      Refresh_Shop (E);
      Bump_Save_Revision (E);
   end Finish_V2_Run;

   procedure Finish (E : in out Engine_State) is
      M renames E.Match;
      S renames E.Save;
      A renames S.Active;
      Won : constant Boolean := M.Outcome in Match.Outcome_Player_Win |
        Match.Outcome_Player_Overkill_Win;
      Run_Won : constant Boolean := (if E.Reverse_Boss_Active then not Won else Won);
      Run_Overkill : constant Boolean :=
        (if E.Reverse_Boss_Active then M.Outcome = Match.Outcome_Player_Overkill_Loss
         else M.Outcome = Match.Outcome_Player_Overkill_Win);
      Previous_Trophies : constant U16 := S.Trophies_Mask;
      Previous_Buffs : constant U8 := S.Next_Round_Soul_Flags;
      Previous_Stat_Offer : constant U8 := S.Stat_Soul_Offer_Id;
      Previous_Buff_Offer : constant U8 := S.Buff_Soul_Offer_Id;
      Previous_Cursed_Claim : constant U8 := S.Cursed_Offer_Claimed;
      Previous_Search_Cap : constant U8 := S.Search_Used_And_Cap;
      Triggered : Boolean;
      Ending : Ending_Id;
   begin
      if M.Outcome = Match.Outcome_Draw and then E.Run_Kind /= 1 then
         -- Start syncs the reward before rebuilding this round in the current run.
         if E.Run_Kind = 6 then E.Pass_Play_Turn := 3; end if;
         E.Challenger_Timer := 0;
         Start (E);
         return;
      end if;
      Sync (E);
      A.Souls_Swallowed := A.Souls_Swallowed and not Profile_Transfer.Rank_V_Mask;
      E.Run_Turns := E.Run_Turns + Natural'Min (M.Turn_Number, Natural'Last - E.Run_Turns);
      if Run_Won then
         if E.Run_Wins < Natural'Last then E.Run_Wins := E.Run_Wins + 1; end if;
         if Run_Overkill and then E.Run_Overkills < Natural'Last then
            E.Run_Overkills := E.Run_Overkills + 1;
         end if;
         if M.Config.Ai_Personality >= 1 then
            S.Trophies_Mask := S.Trophies_Mask or Challenges.Trophy_Mind_Reader;
         end if;
         if E.Reverse_Boss_Active then S.Trophies_Mask := S.Trophies_Mask or Challenges.Trophy_Boss_Femme; end if;
      end if;
      if E.Run_Kind /= 0 then
         if Run_Won then S.Win_Count := S.Win_Count + 1; end if;
         if Run_Overkill then S.Overkill_Count := S.Overkill_Count + 1; end if;
         Finish_V2_Run (E, Run_Won);
         return;
      end if;
      Save.Evaluate_Ending_After_Match
        (S, M.Player_Intox, M.Player_Max, M.Outcome = Match.Outcome_Self_Pollution,
         Won, Triggered, Ending);
      if Triggered then E.Selected_Ending := Unsigned_8 (Ending_Id'Pos (Ending) + 1); end if;
      E.Ending_From_Loss := Triggered and not Won;
      A.Search_After_Loss := not Won;
      if E.Search.Enabled then
         E.Search := (others => <>);
         A.Stored_Search := Search_Reference.Empty_Stored;
      end if;
      Visit (E, Loc_Bar);
      if not Won then
         S.Search_Used_And_Cap := 0;
         S.Cursed_Offer_Claimed := 0;
         A.Has_Lost_This_Run := True;
         if E.Bar3D.Active_Candles > 0 then
            E.Bar3D.Active_Candles := E.Bar3D.Active_Candles - 1;
            if M.Outcome = Match.Outcome_Player_Overkill_Loss then
               Visit (E, Loc_Restroom_Overkill_Pending);
               Capture (E, Save.Restroom_Overkill_Stairs);
            else
               Visit (E, Loc_Restroom);
            end if;
         end if;
      else
         S.Win_Count := S.Win_Count + 1;
         if M.Terminal_Card_Played = Card_Pukey_Kiss or M.Pukey_Kiss_Used then
            S.Goddess_Fragment_Ever_Seen := True;
            A.Key_Flags := A.Key_Flags or 8;
            Bump_Save_Revision (E);
         end if;
         if M.Outcome = Match.Outcome_Player_Overkill_Win then
            S.Overkill_Count := S.Overkill_Count + 1;
            if A.Story_Stage in 3 .. 4 then
               E.Bar3D.Room_Door_Unlocked := True;
               A.Key_Flags := A.Key_Flags or 2;
               Bump_Save_Revision (E);
            end if;
         end if;
         if Uses_Mirror_Key (E) then
            A.Round_Index := Natural'Min (A.Round_Index + 1, E.Keys (A.Story_Stage).Wins);
         elsif A.Story_Stage <= 4 and A.Round_Index >= 2 then
            case A.Story_Stage is
               when 1 | 2 =>
                  A.Story_Stage := A.Story_Stage + 1;
                  A.Round_Index := 0;
                  Capture (E, (if A.Story_Stage = 2 then Save.Lv2_Start else Save.Lv3_Start));
               when 3 =>
                  A.Key_Flags := A.Key_Flags or 3;
                  Bump_Save_Revision (E);
                  Capture (E, Save.Lv3_Both_Keys_Stool_Choice);
               when others =>
                  A.Round_Index := 3;
                  Capture (E, Save.Lv4_Final_Two_Glasses);
            end case;
         elsif A.Round_Index < 98 then
            A.Round_Index := A.Round_Index + 1;
         end if;
         if E.Selected_Ending = 0 and then E.PvP.Connected_Mask = 0 then
            S.Search_Used_And_Cap := Shift_Left (Search_Capacity_For_Intox (M.Player_Intox), 4);
            if A.Story_Stage <= 5 and then E.Navigation.Cells /= System.Null_Address then
               -- Derive the search draw from the duel checkpoint without advancing its bottle stream.
               A.Stored_Search := Search_Draw.Roll
                 (E.Search_Catalog, A.Bottles (0) xor Rotate_Left (A.Bottles (2), 17),
                  E.Bar3D.Earned_Souls_Mask, A.Souls_Swallowed, M.Player_Intox, S.Lust_Tip);
               E.Search := Search_Reference.Read_Stored (A.Stored_Search);
            end if;
            Roll_Extra_Soul_Offers (E);
         end if;
         if M.Config.Story_Stage = 3 and E.Bar3D.Room_Door_Unlocked
           and not S.Snapshots (Save.Lv3_Post_First_Overkill_Room).Occupied
         then
            Capture (E, Save.Lv3_Post_First_Overkill_Room);
         end if;
      end if;
      S.Next_Round_Soul_Flags := 0;
      if Previous_Buffs /= S.Next_Round_Soul_Flags or else Previous_Stat_Offer /= S.Stat_Soul_Offer_Id
        or else Previous_Buff_Offer /= S.Buff_Soul_Offer_Id or else Previous_Cursed_Claim /= S.Cursed_Offer_Claimed
        or else Previous_Search_Cap /= S.Search_Used_And_Cap
      then
         Bump_Save_Revision (E);
      end if;
      Sync (E);
      Sync_Bar_Extra_Spots (E);
      Award_Match_XP (E);
      Challenges.Evaluate_Trophies (S);
      if S.Trophies_Mask /= Previous_Trophies then Bump_Save_Revision (E); end if;
      Refresh_Shop (E);
   end Finish;

   procedure Sound (E : in out Engine_State; Bits : Unsigned_16);

   procedure Enter_First_Win_Page (E : in out Engine_State; Row : U8) is
   begin
      E.First_Win_Row := Row;
      E.First_Win_Page := Pak.Read_First_Win_Page (E.Pak, E.First_Win, Row);
      E.First_Win_Delay := E.First_Win_Page.Ticks;
      if E.First_Win_Page.Line /= 0 and then (E.First_Win_Delay = 0 or else E.First_Win_Page.Automatic) then
         E.Reaction_Voice_Id := 144 + E.First_Win_Page.Line;
      end if;
   end Enter_First_Win_Page;

   procedure Open_First_Win_Summary (E : in out Engine_State) is
   begin
      Finish (E);
      E.First_Win_Outro := True;
      E.First_Win_Delay := E.First_Win.Search_Wait;
      E.First_Win_Fade_Left := E.First_Win.Search_Fade;
      E.Pause_Page := Menu_Progress;
   end Open_First_Win_Summary;

   function First_Win_Blackout (E : Engine_State) return U8 is
   begin
      if not E.First_Win_Outro or else E.First_Win_Row /= 0 then return 0; end if;
      if E.First_Win_Delay > 0 or else E.Pause_Page = Menu_Progress then return 255; end if;
      if E.First_Win.Search_Fade = 0 then return 0; end if;
      return U8 (255 * E.First_Win_Fade_Left / E.First_Win.Search_Fade);
   end First_Win_Blackout;

   procedure Advance_First_Win (E : in out Engine_State; Confirmed : Boolean) is
   begin
      if E.First_Win_Closing then
         if E.First_Win_Delay > 0 then
            E.First_Win_Delay := E.First_Win_Delay - 1;
         end if;
         if E.First_Win_Delay = 0 then Open_First_Win_Summary (E); end if;
      elsif E.First_Win_Row = 0 then
         Enter_First_Win_Page (E, 1);
         if E.First_Win.Sting then Sound (E, Sfx_First_Win); end if;
      elsif E.First_Win_Delay > 0 then
         E.First_Win_Delay := E.First_Win_Delay - 1;
         if E.First_Win_Delay = 0 and then E.First_Win_Page.Line /= 0
           and then not E.First_Win_Page.Automatic
         then
            E.Reaction_Voice_Id := 144 + E.First_Win_Page.Line;
         end if;
      elsif E.First_Win_Page.Automatic or else Confirmed then
         if E.First_Win_Row = E.First_Win.Duel_End then
            E.First_Win_Closing := True;
            E.First_Win_Delay := E.First_Win.Summary_Wait;
            if E.First_Win_Delay = 0 then Open_First_Win_Summary (E); end if;
         else
            Enter_First_Win_Page (E, E.First_Win_Row + 1);
         end if;
      end if;
   end Advance_First_Win;

   procedure Stool (E : in out Engine_State; Choice : U8) is
      A renames E.Save.Active;
      Triggered : Boolean;
      Ending : Ending_Id;
   begin
      Sync (E);
      if Uses_Mirror_Key (E) and then A.Round_Index >= E.Keys (A.Story_Stage).Wins
        and then (A.Key_Flags and Key_Flag (A.Story_Stage)) /= 0
      then
         A.Story_Stage := A.Story_Stage + 1;
         A.Round_Index := 0;
         if A.Story_Stage = 3 then
            A.Key_Flags := A.Key_Flags and not U8'(3);
            Bump_Save_Revision (E);
         end if;
         E.Search := (others => <>);
         A.Stored_Search := Search_Reference.Empty_Stored;
         Capture (E, (if A.Story_Stage = 2 then Save.Lv2_Start else Save.Lv3_Start));
      elsif A.Story_Stage = 3 and (A.Key_Flags and 3) = 3 then
         Save.Evaluate_Stool_Choice
           (E.Save, Save.Stool_Choice'Val (U8'Min (2, Choice)), Triggered, Ending);
         if Triggered then
            E.Selected_Ending := Unsigned_8 (Ending_Id'Pos (Ending) + 1);
            return;
         end if;
         A.Key_Flags := A.Key_Flags or 4;
         Bump_Save_Revision (E);
         A.Story_Stage := 4;
         A.Round_Index := 0;
         Capture (E, Save.Lv4_Start);
      elsif A.Story_Stage = 4 and A.Round_Index >= 3 then
         Save.Evaluate_Lv4_Final_Glasses (E.Save, A.Round_Index, Choice = 0,
                                         Triggered, Ending);
         if Triggered then
            E.Selected_Ending := Unsigned_8 (Ending_Id'Pos (Ending) + 1);
            if Ending = Ending_Goddess_Regained then return; end if;
         end if;
         A.Story_Stage := 5;
         A.Round_Index := 0;
         E.Match.Coins := 300;
         return;
      end if;
      Start (E);
   end Stool;

   procedure Sound (E : in out Engine_State; Bits : Unsigned_16) is
   begin
      E.Sfx_Event_Mask := E.Sfx_Event_Mask or Bits;
   end Sound;

   procedure Cycle (E : in out Engine_State; Step : Integer; Count : Positive) is
   begin
      if Step /= 0 then
         E.Ui_Cursor := U8 ((Integer (E.Ui_Cursor) + Step) mod Count);
         Sound (E, 1);
      end if;
   end Cycle;

   procedure One_Shot (E : in out Engine_State; Reel : U8; Clip : U32) is
   begin
      E.One_Shot_Reel := Reel;
      E.One_Shot_Clip := Clip;
      E.Video_Timer_Ms := 1800;
   end One_Shot;

   function Is_Cheers_Clip (Clip : U32) return Boolean is
     (Clip in 6 | 13 | 514 | 515);

   function Match_Stage (M : Match.Match_State) return Positive is
     (Natural'Max (1, Natural'Min (5, M.Config.Story_Stage)));

   function Is_Tenth_Round (M : Match.Match_State) return Boolean is
     ((M.Config.Round_Index + 1) mod 10 = 0);

   procedure One_Shot_Exact (E : in out Engine_State; Reel : U8; Clip : U32) is
      Found : Boolean;
      Cue : Pak.Video_Cue;
   begin
      One_Shot (E, Reel, Clip);
      Pak.Lookup_Cue (E.Pak, U32 (Reel), Clip, Found, Cue);
      if Found and then Cue.End_PTS > Cue.Start_PTS then
         E.Video_Timer_Ms := U32 (U64'Max (300, U64'Min (U64 (U32'Last),
                                         (Cue.End_PTS - Cue.Start_PTS) / 1_000)));
      end if;
   end One_Shot_Exact;

   function Cue_Exists (E : Engine_State; Ref : Pak.Fam_Clip_Ref; Need_Loop : Boolean := False)
                        return Boolean is
      Found : Boolean;
      Cue : Pak.Video_Cue;
   begin
      if Ref.Clip = 0 then return False; end if;
      Pak.Lookup_Cue (E.Pak, U32 (Ref.Reel), Ref.Clip, Found, Cue);
      return Found and then (not Need_Loop or else (Cue.Flags and 1) /= 0);
   end Cue_Exists;

   function Final_Drink_Ref (E : Engine_State) return Pak.Fam_Clip_Ref is
      Specials : constant Pak.Fam_Special_Clips := Pak.Read_Fam_Specials (E.Pak);
   begin
      if Cue_Exists (E, Specials.Final_Drink) then return Specials.Final_Drink; end if;
      return (0, 260);
   end Final_Drink_Ref;

   function Resolve_Fam_Fallback
     (E : Engine_State; Kind : Pak.Fam_Anim_Kind; M : Match.Match_State; Intox : Natural)
      return Pak.Fam_Clip_Ref
   is
      use type Pak.Fam_Anim_Kind;
      Stage : constant Positive range 1 .. 5 := Match_Stage (M);
      Tenth : constant Boolean := Is_Tenth_Round (M);
      Ref : Pak.Fam_Clip_Ref;
      Id : U32;
   begin
      if M.Femme_Defeat_Sealed and then Kind = Pak.Fam_Cheers then
         declare
            Specials : constant Pak.Fam_Special_Clips := Pak.Read_Fam_Specials (E.Pak);
         begin
            if Cue_Exists (E, Specials.Final_Cheers) then
               return Specials.Final_Cheers;
            end if;
         end;
         if Cue_Exists (E, (7, 515)) then return (7, 515); end if;
         if Cue_Exists (E, (7, 514)) then return (7, 514); end if;
         if Cue_Exists (E, (0, 13)) then return (0, 13); end if;
         return (0, 6);
      elsif M.Femme_Defeat_Sealed and then
        Kind in Pak.Fam_Drink_Weak | Pak.Fam_Drink_Strong
      then
         return Final_Drink_Ref (E);
      end if;

      Ref := Pak.Select_Fam_Clip (E.Pak, Kind, U32 (Stage), U32 (Intox), Tenth);
      if Ref.Clip /= 0 and then
        Cue_Exists (E, Ref, Need_Loop => Kind = Pak.Fam_Suggest and then Ref.Clip = 519)
      then
         return Ref;
      end if;

      case Kind is
         when Pak.Fam_Idle =>
            Id :=
              (case Stage is
                  when 1 => (if Intox < 9 then 1 else 15),
                  when 2 => (if Intox < 9 then 1 elsif Intox <= 26 then 15 else 16),
                  when 3 => (if Intox < 14 then 1 elsif Intox <= 26 then 15
                             elsif Intox <= 40 then 16 else 2),
                  when 4 => (if Intox < 36 then 14 else 3),
                  when 5 => (if Tenth then (if Intox < 36 then 14 else 3)
                             elsif Intox < 19 then 1 elsif Intox <= 35 then 15
                             elsif Intox <= 54 then 16 else 2));
            if Id in 14 .. 16 and then not Cue_Exists (E, (0, Id), Need_Loop => True) then
               declare
                  Cap : constant Positive := Integer'Max (1, M.Femme_Max);
               begin
                  Id := (if Intox * 3 < Cap then 1 elsif Intox * 3 < 2 * Cap then 2 else 3);
               end;
            end if;
            return (0, Id);

         when Pak.Fam_Cheers =>
            Id := Match.Femme_Cheers_Cue (M);
            if Id = 514 and then Cue_Exists (E, (7, 514)) then return (7, 514); end if;
            if Id /= 6 and then Cue_Exists (E, (0, 13)) then return (0, 13); end if;
            return (0, 6);

         when Pak.Fam_Suggest | Pak.Fam_Suggest_Yes =>
            Id :=
              (case Stage is
                  when 1 => 516,
                  when 2 => (if Intox <= 26 then 516 else 517),
                  when 3 => (if Intox <= 26 then 516 elsif Intox <= 40 then 517 else 518),
                  when 4 => 519,
                  when 5 => (if Tenth then 519 elsif Intox <= 35 then 516
                             elsif Intox <= 54 then 517 else 518));
            if Kind = Pak.Fam_Suggest_Yes then Id := Id + 4; end if;
            Ref := (7, Id);
            if Cue_Exists (E, Ref, Need_Loop => Id = 519) then return Ref; end if;
            return (0, (if Kind = Pak.Fam_Suggest_Yes then 9 else 0));

         when Pak.Fam_Drink_Weak | Pak.Fam_Drink_Strong =>
            return (0, Match.Femme_Drink_Cue
              (Stage, M.Config.Round_Index, Intox,
               Strong => Kind = Pak.Fam_Drink_Strong, Defeat_Sealed => False));
      end case;
   end Resolve_Fam_Fallback;

   function Is_Reference_Search (E : Engine_State) return Boolean is
     (E.Search.Enabled and then E.Scene = Scene_Bar3D and then E.Navigation.Cells /= System.Null_Address
      and then not E.Save.Active.Search_After_Loss);

   procedure Apply_Profile (S : in out Save.Save_State; P : Profile_Transfer.Profile_Data) is
      A renames S.Active;
   begin
      S.Strong_1_5x_Unlocked := P.Strong_Unlocked;
      S.Total_XP_Drunk := P.Total_XP;
      S.Player_Level := P.Player_Level;
      S.Earned_Candles := P.Earned_Candles;
      S.Persistent_Coins := P.Coins;
      S.Endings_Unlocked_Mask := P.Endings_Mask;
      S.Seen_Riveder := Save.Is_Ending_Unlocked (S, Ending_Riveder_Le_Stelle);
      S.Darling_Died_Unlocked := Save.Is_Ending_Unlocked (S, Ending_Darling_Died);
      S.Earned_Souls_Bitset := P.Earned_Souls_Mask;
      S.Goddess_Fragment_Ever_Seen := P.Fragment_Seen;
      S.Lust_Tip := P.Lust_Tip;
      S.Earned_Cursed_Count := P.Earned_Cursed;
      S.Earned_Lost_Tier := P.Earned_Lost;
      S.Earned_Virtue_Count := P.Earned_Virtue;
      S.Virtue_Earned_Mask := P.Virtue_Mask;
      S.Win_Count := P.Win_Count;
      S.Trick_Ranks := P.Trick_Ranks;
      S.Soul_Trick_Ranks := P.Soul_Trick_Ranks;
      S.Next_Round_Soul_Flags := P.Next_Round_Buffs;
      S.Stat_Soul_Offer_Id := P.Stat_Soul_Offer_Id;
      S.Buff_Soul_Offer_Id := P.Buff_Soul_Offer_Id;
      S.Search_Used_And_Cap := P.Search_Used_And_Cap;
      A.Story_Stage := P.Story_Stage;
      A.Round_Index := P.Round_Index;
      A.Location := P.Location;
      A.Difficulty := (if P.Difficulty_Strong then Diff_Strong else Diff_Straight);
      A.Max_Intox_Delta := P.Max_Intox_Delta;
      A.Cursed_Count := P.Earned_Cursed;
      A.Lost_Tier := P.Earned_Lost;
      A.Candles_Left := P.Active_Candles;
      A.Virtue_Count := P.Earned_Virtue;
      A.Key_Flags := P.Key_Flags;
      A.Room_Visits := P.Room_Visits;
      A.Triptych_Progress := P.Triptych_Progress;
      A.Chat_Buff := P.Chat_Buff;
      A.Souls_Swallowed := P.Active_Souls_Mask;
      for D in Search_Reference.Drink_Index loop
         if (P.Pending_Rank5_Boosts and Shift_Left (U8'(1), D)) /= 0 then
            A.Souls_Swallowed := A.Souls_Swallowed or Search_Reference.Unlock (D, Search_Reference.Boost_Rank);
         end if;
      end loop;
      A.Has_Lost_This_Run := P.Has_Lost_This_Run;
      A.Search_After_Loss := P.Search_After_Loss;
      A.Occupied := True;
      A.Stored_Search := P.Stored_Search;
   end Apply_Profile;

   function Load_Search_Reference (View_Ptr : System.Address; Persist : Boolean) return U8 is
      View : Mmap_View with Import, Address => View_Ptr;
      use Search_Reference;
   begin
      if not Ready then return Not_Ready; end if;
      if View_Ptr = System.Null_Address or else View.Base_Ptr = System.Null_Address or else
        View.Byte_Length not in Header_Size .. Profile_Transfer.Max_File_Size
        or else (not Persist and then View.Byte_Length > Max_File_Size)
      then
         return Invalid_Argument;
      end if;
      declare
         E renames Pointers.To_Pointer (Engine_Addr).all;
         Data : Search_Reference.Bytes (1 .. Natural (View.Byte_Length))
           with Import, Address => View.Base_Ptr;
         Previous_Save : constant Save.Save_State := E.Save;
         Previous_Search : constant Reference := E.Search;
         Previous_Preview : constant Boolean := E.Search_Preview;
         Candidate : Save.Save_State := Previous_Save;
         State : Reference;
         Valid : Boolean;
      begin
         if not E.Reference_Eligible or else E.Tick_Counter /= 0 or else E.Scene /= Scene_Title
           or else (not Persist and then E.Save.Mode /= Reflux_Extended)
         then
            return Invalid_Argument;
         end if;
         if Persist and then Data (1 .. 4) = [79, 80, 70, 49] then  -- OPF1
            declare
               P : constant Profile_Transfer.Profile_Data := Profile_Transfer.Read (Data);
            begin
               if not P.Valid then return Invalid_Data; end if;
               if P.Has_Search and then E.Navigation.Cells = System.Null_Address then
                  return Invalid_Argument;
               end if;
               Apply_Profile (Candidate, P);
               State := P.Search;
            end;
         else
            if E.Navigation.Cells = System.Null_Address or else View.Byte_Length > Max_File_Size then
               return Invalid_Argument;
            end if;
            State := Read (Data);
            if not State.Enabled then return Invalid_Data; end if;
            if Persist then Candidate.Active.Stored_Search := Store (Data); end if;
            Candidate.Persistent_Coins := State.Coins;
            Candidate.Active.Round_Index := 1;
            Candidate.Win_Count := 1;
            Candidate.Earned_Souls_Bitset := State.Acquired;
            Candidate.Active.Souls_Swallowed := State.Acquired;
         end if;
         Candidate.Snapshot_Occupied_Mask := 0;
         Candidate.Snapshots := [others => (others => <>)];
         E.Save := Candidate;
         E.Search := State;
         E.Search_Preview := not Persist;
         Restore (E, Valid);
         if not Valid then
            E.Save := Previous_Save;
            E.Search := Previous_Search;
            E.Search_Preview := Previous_Preview;
            return Invalid_Data;
         end if;
         -- Stored references omit the original coin balance.
         E.Search := State;
         E.Reference_Eligible := False;
         E.Fresh_Starter := False;
         E.Opening_Left := 0;
         E.Prologue_Next := 0;
         Bump_Save_Revision (E);
      end;
      return OK;
   end Load_Search_Reference;

   function Mount_Search_Reference (View_Ptr : System.Address) return U8 is
     (Load_Search_Reference (View_Ptr, Persist => False));

   function Import_Search_Reference (View_Ptr : System.Address) return U8 is
     (Load_Search_Reference (View_Ptr, Persist => True));

   function Import_Profile (View_Ptr : System.Address) return U8 is
     (Load_Search_Reference (View_Ptr, Persist => True));

   function Query_Search_Offer (Offer_Ptr : System.Address) return U8 is
      Output : Search_Offer_UI with Import, Address => Offer_Ptr;
   begin
      if not Ready then return Not_Ready; end if;
      if Offer_Ptr = System.Null_Address then return Invalid_Argument; end if;
      declare
         E renames Pointers.To_Pointer (Engine_Addr).all;
      begin
         Output := (Enabled => Flag (E.Search.Enabled), Available => 0, Focus => 0, Drink => 0, Price => 0,
                    Acquisition => Soul_Phase'Enum_Rep (E.Soul_Playback), Sound_Events => E.Soul_Sounds, Rank => 1,
                    Key => U8 (E.Acquired_Key));
         if E.Soul_Playback = Soul_Key_Reveal and then E.Soul_Tick >= E.Key_Reveal.Picture_Tick then
            Output.Price := Unsigned_16 (U32'Min (255, (E.Soul_Tick - E.Key_Reveal.Picture_Tick) * 255
                                                        / E.Key_Reveal.Picture_Fade));
         end if;
         if E.Chosen_Key /= 0 and then E.Pause_Page = Menu_Search_Offer then
            Output.Key := U8 (E.Chosen_Key);
         elsif E.Pause_Page /= Menu_Search_Offer and then Output.Key = 0
           and then E.Bar3D.Active_Prompt = Bar3D.Zone_Id'Pos (Bar3D.Zone_Wall_Mirror) + 1
         then
            Output.Key := U8 (Ready_Key (E));
         end if;
         if Is_Reference_Search (E) then
            if not Search_Exhausted (E.Save) then
               Output.Available := Search_Reference.Available
                 (E.Search, Search_Reference.Taken (E.Save.Active.Stored_Search, E.Bar3D.Earned_Souls_Mask));
            end if;
            if E.Soul_Playback /= Soul_Inactive then
               Output.Drink := U8 (E.Soul_Drink);
               Output.Rank := U8 (E.Soul_Grade);
            end if;
            if E.Search_Focus > 0 then
               declare
                  Item renames E.Search.Offers (E.Search_Focus);
               begin
                  Output.Focus := U8 (E.Search_Focus);
                  Output.Drink := U8 (Item.Drink);
                  Output.Rank := U8 (Item.Rank);
                  Output.Price := Unsigned_16 (Item.Price);
               end;
            end if;
         end if;
      end;
      return OK;
   end Query_Search_Offer;

   function Query_Key_Choice (Choice_Ptr : System.Address) return U8 is
      Output : Key_Dialogue_Choice with Import, Address => Choice_Ptr;
   begin
      if not Ready then return Not_Ready; end if;
      if Choice_Ptr = System.Null_Address then return Invalid_Argument; end if;
      Output := (others => 0);
      declare
         E renames Pointers.To_Pointer (Engine_Addr).all;
      begin
         if E.Key_Talk_Cursor > 0 then
            declare
               Row renames E.Key_Followup.Rows (E.Key_Talk_Cursor);
            begin
               Output := (Row.First_Choice, Row.Second_Choice, E.Key_Talk_Choice);
            end;
         end if;
      end;
      return OK;
   end Query_Key_Choice;

   procedure Focus_Bar_Speaker (E : in out Engine_State) is
      B renames E.Bar3D;
   begin
      if E.Bar_Dialogue_Focus or else Pak.Bar_Motion_Clip (E.Pak, E.Bar_Dialogue_Line) = 0 then return; end if;
      E.Bar_Previous_Yaw := B.Yaw_Rad;
      E.Bar_Previous_Pitch := B.Pitch_Rad;
      -- Match the speaker plane behind the counter in the bar renderer.
      B.Yaw_Rad := Ada.Numerics.Elementary_Functions.Arctan
        (B.Pos_X - (if E.Navigation.Cells = System.Null_Address then 1.9 else 0.0), B.Pos_Z + 3.30);
      B.Pitch_Rad := 0.0;
      E.Bar_Dialogue_Focus := True;
   end Focus_Bar_Speaker;

   procedure Set_Key_Talk_Row (E : in out Engine_State; Next_Row : Pak.Key_Talk_Index) is
   begin
      E.Key_Talk_Cursor := Next_Row;
      E.Key_Talk_Choice := 0;
      if Next_Row = 0 then
         E.Bar_Dialogue_Open := False;
         E.Bar_Dialogue_Line := 0;
         if E.Bar_Dialogue_Focus then
            E.Bar3D.Yaw_Rad := E.Bar_Previous_Yaw;
            E.Bar3D.Pitch_Rad := E.Bar_Previous_Pitch;
            E.Bar_Dialogue_Focus := False;
         end if;
      else
         E.Bar_Dialogue_Open := True;
         declare
            Line : constant U8 := E.Key_Followup.Rows (Next_Row).Line;
         begin
            if Line /= 0 then
               E.Bar_Dialogue_Line := Line;
               Focus_Bar_Speaker (E);
            end if;
         end;
      end if;
   end Set_Key_Talk_Row;

   function Key_Talk_Brighten (E : Engine_State) return U32 is
      Intro renames E.Key_Followup.Intro;
   begin
      return Intro.Fade_Out + (if E.Key_Talk_Transition = Talk_Leave then 0 else Intro.Hold);
   end Key_Talk_Brighten;

   function Key_Talk_Blackout (E : Engine_State) return U8 is
      Intro renames E.Key_Followup.Intro;
      Tick : constant U32 := E.Key_Talk_Tick;
      Brighten : constant U32 := Key_Talk_Brighten (E);
   begin
      if E.Key_Talk_Transition = Talk_Steady then return 0; end if;
      if Tick < Intro.Fade_Out then return U8 (255 * Tick / Intro.Fade_Out); end if;
      if Tick <= Brighten then return 255; end if;
      return U8 (255 - 255 * (Tick - Brighten) / Intro.Fade_In);
   end Key_Talk_Blackout;

   procedure Start_Key_Talk_Fade (E : in out Engine_State; Mode : Key_Talk_Fade;
                                  Target : Pak.Key_Talk_Index) is
   begin
      E.Key_Talk_Transition := Mode;
      E.Key_Talk_Target := Target;
      E.Key_Talk_Tick := 1;
   end Start_Key_Talk_Fade;

   procedure Step_Key_Talk_Fade (E : in out Engine_State) is
      Intro renames E.Key_Followup.Intro;
   begin
      E.Key_Talk_Tick := E.Key_Talk_Tick + 1;
      if E.Key_Talk_Tick = Intro.Fade_Out then
         case E.Key_Talk_Transition is
            when Talk_Enter =>
               E.Bar3D.Pos_X := Intro.X;
               E.Bar3D.Pos_Y := 0.0;
               E.Bar3D.Pos_Z := Intro.Z;
               E.Bar3D.Yaw_Rad := Intro.Yaw;
               E.Bar3D.Pitch_Rad := Intro.Pitch;
            when Talk_Reveal_Speaker | Talk_Leave =>
               Set_Key_Talk_Row (E, E.Key_Talk_Target);
            when Talk_Steady => null;
         end case;
      elsif E.Key_Talk_Tick = Key_Talk_Brighten (E) + Intro.Fade_In then
         if E.Key_Talk_Transition = Talk_Enter then Set_Key_Talk_Row (E, E.Key_Talk_Target); end if;
         E.Key_Talk_Transition := Talk_Steady;
      end if;
   end Step_Key_Talk_Fade;

   procedure Open_Extra_Soul_Offer (E : in out Engine_State; Kind, Id : U8; Price : Unsigned_16) is
   begin
      E.Extra_Soul_Kind := Kind;
      E.Extra_Soul_Id := Id;
      E.Extra_Soul_Price := Price;
      E.Extra_Soul_Offer_Open := True;
      E.Chosen_Key := 0;
      E.Search_Focus := 0;
      E.Pause_Page := Menu_Search_Offer;
      E.Pause_Cursor := 0;
   end Open_Extra_Soul_Offer;

   procedure Explore (E : in out Engine_State; Input : Input_Frame; Pressed : U32;
                      Dir_X, Dir_Y : Integer; Bar_Walk_DT : Float) is
      use Bar3D;
      B renames E.Bar3D;
      S renames E.Save;
      Triggered : Boolean := False;
      Ending : Ending_Id;
   begin
      E.Search_Focus := 0;
      Sync_Bar_Extra_Spots (E);
      if E.Stool_Menu /= 0 then
         declare
            Row_Count : constant Positive :=
              (if E.Stool_Menu = 2 then 3 elsif E.Stool_Menu = 4 then 2
               elsif Stage5_Skip_Can_Advance10 (E) then 4 else 3);
         begin
            Cycle (E, Dir_Y, Row_Count);
         end;
         if (Pressed and Confirm) /= 0 then
            if E.Stool_Menu = 6 then
               if E.Ui_Cursor = 0 then
                  E.Stool_Menu := 0;
                  Stool (E, 0);
               elsif E.Ui_Cursor = 1 or else
                 (Stage5_Skip_Can_Advance10 (E) and then E.Ui_Cursor = 2)
               then
                  declare
                     Cost : constant Natural := (if E.Ui_Cursor = 1 then 400 else 800);
                     Rounds : constant Natural := (if E.Ui_Cursor = 1 then 5 else 10);
                  begin
                     if E.Match.Coins >= Cost then
                        E.Match.Coins := E.Match.Coins - Cost;
                        E.Save.Active.Round_Index := E.Save.Active.Round_Index + Rounds;
                        Sync (E);
                        Bump_Save_Revision (E);
                        E.Stool_Menu := 0;
                        Start (E);
                     else
                        Sound (E, 4);
                     end if;
                  end;
               else
                  E.Stool_Menu := 0;
               end if;
            else
               E.Stool_Menu := 0;
               Stool (E, E.Ui_Cursor);
            end if;
         elsif (Pressed and Cancel) /= 0 then
            E.Stool_Menu := 0;
         end if;
         return;
      end if;
      if E.Key_Talk_Transition /= Talk_Steady then
         Step_Key_Talk_Fade (E);
         return;
      elsif E.Key_Talk_Cursor /= 0 then
         declare
            Row renames E.Key_Followup.Rows (E.Key_Talk_Cursor);
         begin
            if Row.First_Choice /= 0 then
               if Dir_X /= 0 or else Dir_Y /= 0 then
                  E.Key_Talk_Choice := E.Key_Talk_Choice xor 1;
                  Sound (E, 1);
               end if;
            end if;
            if (Pressed and (Confirm or Interact)) /= 0 then
               declare
                  Next_Row : constant Pak.Key_Talk_Index :=
                    (if E.Key_Talk_Choice = 0 then Row.Next_Row else Row.Alternate);
               begin
                  if E.Key_Followup.Intro.Fade_Out /= 0 and then Next_Row = 0 then
                     Start_Key_Talk_Fade (E, Talk_Leave, 0);
                  elsif E.Key_Followup.Intro.Fade_Out /= 0 and then E.Key_Talk_Cursor = E.Key_Talk_First then
                     Start_Key_Talk_Fade (E, Talk_Reveal_Speaker, Next_Row);
                  else
                     Set_Key_Talk_Row (E, Next_Row);
                  end if;
               end;
            end if;
         end;
         return;
      end if;
      if E.Bar_Dialogue_Open then
         if (Pressed and (Confirm or Cancel)) /= 0 then
            if (Pressed and Cancel) = 0 and then E.Bar_Dialogue_Next /= 0 then
               E.Bar_Dialogue_Line := E.Bar_Dialogue_Next;
               E.Bar_Dialogue_Next := 0;
            else
               if E.Bar_Dialogue_Focus then
                  B.Yaw_Rad := E.Bar_Previous_Yaw;
                  B.Pitch_Rad := E.Bar_Previous_Pitch;
                  E.Bar_Dialogue_Focus := False;
               end if;
               E.Bar_Dialogue_Open := False;
               E.Bar_Dialogue_Line := 0;
               E.Bar_Dialogue_Next := 0;
            end if;
            return;
         end if;
         if E.Bar_Dialogue_Line /= 0 then return; end if;
         if Float (Input.Move_X) /= 0.0 or else Float (Input.Move_Y) /= 0.0
           or else (Pressed and Mirror) /= 0
         then
            E.Bar_Dialogue_Open := False;
         end if;
      end if;
      if (Pressed and Odds_Hud) /= 0 and then not E.Mirror_Open then
         E.Bar_Map_Open := not E.Bar_Map_Open;
      end if;
      if E.Mirror_Open then
         Cycle (E, Dir_Y, 4);
         if Dir_X /= 0 then
            declare
               Values : array (U8 range 0 .. 3) of Natural :=
                 [B.Active_Cursed_Count, B.Active_Lost_Tier, B.Active_Candles, B.Active_Virtue_Count];
               Limits : constant array (U8 range 0 .. 3) of Natural :=
                 [B.Earned_Cursed_Count, B.Earned_Lost_Tier, B.Earned_Candles, B.Earned_Virtue_Count];
               I : constant U8 := E.Ui_Cursor;
               Valid : Boolean;
            begin
               Values (I) := Integer'Max (0, Integer'Min (Limits (I), Values (I) + Dir_X));
               Set_Mirror_Loadout (B, Values (0), Values (1), Values (2), Values (3), Valid);
               if Valid then
                  Sound (E, 1);
                  Sync (E);
               end if;
            end;
         end if;
         if (Pressed and Cancel) /= 0 then E.Mirror_Open := False; end if;
      else
         Step_Movement (B, Float (Input.Move_X), Float (Input.Move_Y),
                        Float (Input.Look_Yaw_Delta) * Camera_Scale (E.Camera_Speed),
                        Float (Input.Look_Pitch_Delta) * Camera_Scale (E.Camera_Speed) *
                          (if E.Invert_Camera_Y then -1.0 else 1.0),
                        1.0 / 60.0, E.Furniture,
                        Walking_Scale (E.Walking_Speed) *
                          (if B.Location = Loc_Bar and E.Navigation.Cells /= System.Null_Address
                           then E.Navigation.Walk_Speed else 1.0),
                        E.Navigation,
                        (if B.Location = Loc_Bar then Bar_Walk_DT else -1.0));
      end if;
      if (Pressed and Mirror) /= 0 then
         E.Mirror_Open := not E.Mirror_Open;
         E.Ui_Cursor := 0;
      end if;
      if Is_Reference_Search (E) and then not Search_Exhausted (E.Save) and then not E.Mirror_Open and then
        not E.Bar_Map_Open and then not E.Bar_Dialogue_Open
      then
         E.Search_Focus := Search_Reference.Focus
           (E.Search, B, E.Navigation.Eye_Height,
            Search_Reference.Taken (E.Save.Active.Stored_Search, B.Earned_Souls_Mask));
         if E.Search_Focus > 0 then
            if (Pressed and (Interact or Confirm)) /= 0 then
               E.Chosen_Key := 0;
               E.Pause_Page := Menu_Search_Offer;
               E.Pause_Cursor := 1;
               Sound (E, 2);
            end if;
            return;
         end if;
      end if;
      if B.Active_Prompt = 0 or else
        ((Pressed and Interact) = 0 and then (E.Mirror_Open or (Pressed and Confirm) = 0))
      then
         return;
      end if;
      Sound (E, 2);
      declare
         Zone : constant Zone_Id := Zone_Id'Val (B.Active_Prompt - 1);
      begin
         case Zone is
            when Zone_Stool =>
               if E.Save.Active.Story_Stage = 3 and (E.Save.Active.Key_Flags and 3) = 3 then
                  E.Stool_Menu := 2;
                  E.Ui_Cursor := 0;
               elsif E.Save.Active.Story_Stage = 4 and E.Save.Active.Round_Index >= 3 then
                  E.Stool_Menu := 4;
                  E.Ui_Cursor := 0;
               elsif E.Save.Active.Story_Stage = 5 and then E.Save.Active.Round_Index <= 93 and then E.Match.Coins >= 400 then
                  E.Stool_Menu := 6;
                  E.Ui_Cursor := 0;
               else
                  Stool (E, 0);
               end if;
            when Zone_Wall_Mirror | Zone_Restroom_Mirror =>
               E.Chosen_Key := (if Zone = Zone_Wall_Mirror and then not E.Mirror_Open then Ready_Key (E) else 0);
               if Zone = Zone_Restroom_Mirror and then Cursed_Mirror_Ready (E) then
                  Open_Extra_Soul_Offer (E, 3, U8 (B.Earned_Cursed_Count + 1), 10);
               elsif E.Chosen_Key /= 0 then
                  E.Search_Focus := 0;
                  E.Pause_Page := Menu_Search_Offer;
                  E.Pause_Cursor := 0;
                  Sound (E, 2);
               else
                  E.Mirror_Open := not E.Mirror_Open;
                  E.Ui_Cursor := 0;
               end if;
            when Zone_Crimson_Stairs =>
               if B.Location = Loc_Restroom_Overkill_Pending then
                  Climb_Restroom_Stairs (B, E.RNG, Triggered);
                  if not Triggered then One_Shot (E, 2, 202); end if;
               end if;
            when Zone_Room_Door =>
               Enter_Femme_Room (B, Triggered);
               if B.Location = Loc_Room then
                  if not Triggered then
                     E.Save.Lust_Tip := True;
                     Bump_Save_Revision (E);
                  end if;
                  Visit (E, Loc_Room);
               end if;
            when Zone_Restroom_Door => Visit (E, Loc_Restroom);
            when Zone_Bar_Return | Zone_Room_Bed_Exit => Visit (E, Loc_Bar);
            when Zone_Barflies =>
               declare
                  Had_Silver : constant Boolean := (E.Save.Active.Key_Flags and Key_Flag (1)) /= 0
                    or else (B.Earned_Souls_Mask and Key_Soul (1)) /= 0;
                  Flags : constant U8 := (if Had_Silver then U8'(2) else 0) or (if E.Save.Lust_Tip then U8'(8) else 0);
                  Pair : constant Pak.Bar_Exchange := Pak.Select_Bar_Exchange
                    (E.Pak, U8 (E.Save.Active.Story_Stage), 0, Flags,
                     E.Tick_Counter xor U64 (E.RNG.Seed32));
               begin
                  E.Bar_Dialogue_Line := Pair.First;
                  E.Bar_Dialogue_Next := Pair.Second;
                  Focus_Bar_Speaker (E);
               end;
               E.Bar_Dialogue_Open := True;
               B.One_Drink_Chat_Buff := True;
               if E.Navigation.Rabbit_Mask = 0 then
                  Inspect_Bunny_Spot (B, Natural (E.Cursor mod 8));
               end if;
            when Zone_Stat_Soul =>
               if S.Stat_Soul_Offer_Id in 1 .. 10 then
                  declare
                     Id : constant U8 := S.Stat_Soul_Offer_Id;
                  begin
                     Open_Extra_Soul_Offer (E, (if Id <= 7 then 1 else 2), (if Id <= 7 then Id else Id - 7), 50);
                  end;
               end if;
            when Zone_Buff_Soul =>
               if S.Buff_Soul_Offer_Id in 1 .. 4 then
                  Open_Extra_Soul_Offer (E, 4, S.Buff_Soul_Offer_Id, 50);
               end if;
            when Zone_Relic_Shop =>
               E.Pause_Page := Menu_Relic_Shop;
               E.Pause_Cursor := 0;
            when Zone_Bunny =>
               declare
                  Bunny_Bit : constant U8 := Shift_Left (U8'(1), B.Active_Bunny);
               begin
                  if (B.Bunny_Spots_Mask and Bunny_Bit) = 0 then
                     E.Match.Coins := Coin_Balance'Min (999, E.Match.Coins + 50);
                     Sound (E, Sfx_Card);
                     S.Trophies_Mask := S.Trophies_Mask or 4;
                     Bump_Save_Revision (E);
                  end if;
                  Inspect_Bunny_Spot (B, B.Active_Bunny);
               end;
            when Zone_Room_Triptych1 | Zone_Restroom_Triptych2 | Zone_Bar_Armor_Triptych3 =>
               declare
                  Painting : constant Pak.Painting_Index := (if Zone = Zone_Room_Triptych1 then 1
                    elsif Zone = Zone_Restroom_Triptych2 then 2 else 3);
               begin
                  if E.Paintings (Painting).First /= 0 and then
                    (Painting /= 2 or else E.Save.Active.Has_Lost_This_Run)
                  then
                     E.Painting := Painting;
                     E.Painting_Row := E.Paintings (Painting).First;
                     E.Painting_Return := E.Scene;
                     E.Scene := Scene_Painting;
                  else
                     Inspect_Triptych (B, Painting, E.Save.Active.Has_Lost_This_Run, Triggered);
                  end if;
               end;
         end case;
      end;
      if Triggered then
         Save.Apply_Bar_Ending (E.Save, B, Triggered, Ending);
         if Triggered then E.Selected_Ending := Unsigned_8 (Ending_Id'Pos (Ending) + 1); end if;
      end if;
      Sync (E);
   end Explore;

   procedure Step_Painting (E : in out Engine_State; Pressed : U32) is
      Triggered : Boolean;
      Ending : Ending_Id;
   begin
      if (Pressed and (Confirm or Interact or Cancel)) = 0 then return; end if;
      if (Pressed and Cancel) = 0 and then E.Painting_Row < E.Paintings (E.Painting).Last then
         E.Painting_Row := E.Painting_Row + 1;
         return;
      end if;
      E.Scene := E.Painting_Return;
      Bar3D.Inspect_Triptych (E.Bar3D, E.Painting, E.Save.Active.Has_Lost_This_Run, Triggered);
      if Triggered then
         Save.Apply_Bar_Ending (E.Save, E.Bar3D, Triggered, Ending);
         if Triggered then E.Selected_Ending := Unsigned_8 (Ending_Id'Pos (Ending) + 1); end if;
      end if;
      Sync (E);
   end Step_Painting;

   procedure Start_Femme_Reaction (E : in out Engine_State; Turbo : Boolean) is
      Stage : constant Positive := Match_Stage (E.Match);
      Tenth : constant Boolean := Is_Tenth_Round (E.Match);
      Voice_Stage : constant U32 := U32 (if Stage = 5 then (if Tenth then 4 else 3) else Stage);
      Ref : Pak.Fam_Clip_Ref;
      Target_Clip : U32;
      Found : Boolean;
      Cue : Pak.Video_Cue;
   begin
      E.Prev_Femme_Drink := E.Match.Femme_Drink_Serial;
      E.Femme_Reaction_Voice := (others => <>);
      E.Femme_Result_Clip := 0;
      E.Femme_Result_Sound_Pending := False;
      if not E.Pak_Mounted then return; end if;
      Ref := (if E.Match.Femme_Defeat_Sealed then Final_Drink_Ref (E)
              else Resolve_Fam_Fallback
                (E, (if E.Match.Femme_Drink_Strong then Pak.Fam_Drink_Strong else Pak.Fam_Drink_Weak),
                 E.Match, E.Match.Femme_Pre_Drink_Intox));
      Target_Clip := Ref.Clip;
      Pak.Lookup_Cue (E.Pak, U32 (Ref.Reel), Target_Clip, Found, Cue);
      if not Found then
         Target_Clip := E.Match.Femme_Drink_Clip;
         Pak.Lookup_Cue (E.Pak, 0, Target_Clip, Found, Cue);
      end if;
      if not Found then Pak.Lookup_Cue (E.Pak, 0, 7, Found, Cue); end if;
      if Found then
         E.Femme_Reaction_Reel := U8 (Cue.Reel_Id);
         E.Femme_Reaction_Clip := Cue.Clip_Id;
         E.Femme_Reaction_Length := (Cue.End_PTS - Cue.Start_PTS) / 16_667 + 1;
         E.Femme_Reaction_Outcome := (Cue.Outcome_PTS - Cue.Start_PTS) / 16_667;
         E.Femme_Reaction_Turbo := Turbo;
         E.Femme_Reaction_Left := E.Femme_Reaction_Length -
           (if Turbo then E.Femme_Reaction_Outcome else 0);
         if Cue.Clip_Id = Target_Clip then
            E.Femme_Reaction_Voice := Pak.Find_Reaction_Voice
              (E.Pak, Cue.Clip_Id, Voice_Stage, E.Femme_Reaction_Length, E.Tick_Counter);
         end if;
         if E.Match.Outcome = Match.Outcome_Ongoing then
            E.Femme_Result_Clip := Pak.Result_Clip
              (E.Pak, U32 (Stage), U32 (E.Match.Femme_Intox),
               Strong => Integer'Max (E.Match.Round_Player_ABV, E.Match.Round_Femme_ABV) >=
                         E.Hand_Timing.Strong_Min,
               Tenth_Round => Tenth);
            if E.Match.Femme_Defeat_Sealed then
               declare
                  Specials : constant Pak.Fam_Special_Clips := Pak.Read_Fam_Specials (E.Pak);
               begin
                  if Specials.Final_Result.Reel = 0 and then Specials.Final_Result.Clip in 261 .. 324
                    and then Cue_Exists (E, Specials.Final_Result, Need_Loop => True)
                  then
                     E.Femme_Result_Clip := Specials.Final_Result.Clip;
                  end if;
               end;
            end if;
            E.Femme_Result_Sound_Pending := E.Femme_Result_Clip /= 0;
         end if;
         E.Video_Timer_Ms := 0;
      end if;
   end Start_Femme_Reaction;

   procedure Step_Femme_Reaction (E : in out Engine_State; Turbo, Resuming : Boolean) is
      -- Turbo presents a 30 fps movie on each tick of the 60 Hz host.
      Advance : constant U64 := (if Turbo then 2 else 1);
      Elapsed : U64;
   begin
      if E.Pause_Page /= Menu_Closed then return; end if;
      -- A seek changes the timeline only when the host re-applies the cue.
      if not Resuming and then (Turbo /= E.Femme_Reaction_Turbo or else
        E.Active_Reel_Id /= E.Femme_Reaction_Reel or else E.Active_Clip_Id /= E.Femme_Reaction_Clip)
      then
         E.Femme_Reaction_Left := E.Femme_Reaction_Length -
           (if Turbo then E.Femme_Reaction_Outcome else 0);
      end if;
      E.Femme_Reaction_Turbo := Turbo;
      Elapsed := E.Femme_Reaction_Length - E.Femme_Reaction_Left;
      if E.Femme_Reaction_Voice.Track /= 0 and then Elapsed + Advance > E.Femme_Reaction_Voice.Tick then
         if Elapsed <= E.Femme_Reaction_Voice.Tick then
            E.Reaction_Voice_Id := E.Femme_Reaction_Voice.Track;
         end if;
         E.Femme_Reaction_Voice.Track := 0;
      end if;
      E.Femme_Reaction_Left := E.Femme_Reaction_Left - U64'Min (E.Femme_Reaction_Left, Advance);
   end Step_Femme_Reaction;

   function Player_Drink_Duration (E : Engine_State) return U32 is
      FPS : constant U32 := E.Hand_Timing.FPS;
   begin
      return (if FPS = 0 then Drink_Ticks
              else (E.Hand_Timing.Drink_Count * 60 + FPS - 1) / FPS);
   end Player_Drink_Duration;

   function Player_Toast_Duration (E : Engine_State) return U32 is
      FPS : constant U32 := E.Hand_Timing.FPS;
   begin
      return (if FPS = 0 then Toast_Ticks - Hold_Ticks
              else (E.Hand_Timing.Toast_Count * 60 + FPS - 1) / FPS);
   end Player_Toast_Duration;

   function Player_Holding_Glass (E : Engine_State) return Boolean is
     (E.Player_Hand_Left > E.Player_Toast_Start);

   function Pending_Player_Alcohol (E : Engine_State) return Boolean is
     (E.Hand_Timing.FPS /= 0 and then E.PvP.Connected_Mask = 0
      and then E.Player_Hand_Left > Player_Drink_Duration (E) - E.Hand_Timing.Alcohol_Ticks);

   procedure Select_Video (E : in out Engine_State; Turbo, Resuming : Boolean;
                           Reel : out U8; Clip : out U32) is
      M renames E.Match;
      Bar_Clip : constant U32 := (if E.Scene = Scene_Bar3D and then E.Bar_Dialogue_Open
                                  then Pak.Bar_Motion_Clip (E.Pak, E.Bar_Dialogue_Line) else 0);
      Awaiting_Toast : constant Boolean := E.Hand_Timing.FPS /= 0
        and then Is_Cheers_Clip (M.Active_Clip_Id) and then Player_Holding_Glass (E);
      Win_Ref : Pak.Fam_Clip_Ref;

      procedure Femme_Idle is
         Ref : constant Pak.Fam_Clip_Ref := Resolve_Fam_Fallback (E, Pak.Fam_Idle, M, M.Femme_Intox);
      begin
         Reel := Ref.Reel;
         Clip := (if Ref.Clip /= 0 then Ref.Clip else 1);
      end Femme_Idle;

      function Player_Defeat_Clip return Pak.Fam_Clip_Ref is
         Specials : constant Pak.Fam_Special_Clips := Pak.Read_Fam_Specials (E.Pak);
         Win_A : Pak.Fam_Clip_Ref;
      begin
         if Cue_Exists (E, Specials.Win_A) then
            Win_A := Specials.Win_A;
         elsif Cue_Exists (E, (7, 524)) then
            Win_A := (7, 524);
         end if;
         if E.Bar3D.Active_Candles <= 1 and then Win_A.Clip /= 0 then return Win_A; end if;
         if Cue_Exists (E, Specials.Win_B, Need_Loop => True) then return Specials.Win_B; end if;
         if Cue_Exists (E, (7, 512), Need_Loop => True) then return (7, 512); end if;
         return Win_A;
      end Player_Defeat_Clip;
   begin
      if E.Soul_Playback = Soul_Key_Reveal then
         Reel := U8 (Pak.Soul_Reel);
         Clip := Pak.Key_Reveal_Clip;
         E.Audio_Stem_Id := Pak.Search_Stem (E.Pak, U32 (E.Save.Active.Story_Stage), E.Bar_Stem);
      elsif E.Soul_Playback = Soul_Praying then
         Reel := U8 (Pak.Soul_Reel);
         Clip := (if E.Acquired_Key = 0 then Pak.Soul_Prayer else U32 (E.Acquired_Key) + 1);
         E.Audio_Stem_Id := Pak.Search_Stem (E.Pak, U32 (E.Save.Active.Story_Stage), E.Bar_Stem);
      elsif E.Scene = Scene_Title then
         Reel := 1;
         Clip := (if E.Opening_Left > 0 then 101 else 100);
         E.Audio_Stem_Id := (if E.Opening_Left > 0 then Opening_Stem else E.Title_Stem);
      elsif E.Scene in Scene_Prologue | Scene_Prologue_Walk then
         Reel := 1;
         Clip := (if E.Scene = Scene_Prologue then E.Prologue_Page.Clip else 0);
         E.Audio_Stem_Id := E.Prologue_Page.Stem;
      elsif E.Scene = Scene_Painting then
         Reel := U8 (Pak.Painting_Reel);
         Clip := U32 (E.Painting);
         E.Audio_Stem_Id := Pak.Painting_Music;
      elsif E.Selected_Ending /= 0 then
         if E.Endings.Count = 11 and then E.Selected_Ending in 1 .. 11 then
            if E.Ending_Page.Video_Clip /= 0 then
               Reel := E.Ending_Page.Video_Reel;
               Clip := U32 (E.Ending_Page.Video_Clip);
            else
               Reel := 1;
               Clip := 0;
            end if;
            E.Audio_Stem_Id := (if E.Ending_Bgm_Stem /= 0 then E.Ending_Bgm_Stem
                               elsif (E.Ending_Page.Flags and 4) /= 0 then Pak.Ending_Bgm_Base + 5
                               else 0);
         else
            Reel := (if E.Selected_Ending = 3 then 2 else 1);
            Clip := (if Reel = 2 then 203 else 110 + U32 ((E.Selected_Ending - 1) mod 4));
            E.Audio_Stem_Id := 3;
         end if;
      elsif E.Scene = Scene_Tabletop then
         if M.Femme_Drink_Serial /= E.Prev_Femme_Drink then Start_Femme_Reaction (E, Turbo); end if;
         if M.Outcome = Match.Outcome_Player_Loss and then E.PvP.Connected_Mask = 0 then
            Win_Ref := Player_Defeat_Clip;
         end if;
         if M.Active_Clip_Id = 5 or else M.Outcome /= Match.Outcome_Ongoing then
            E.Femme_Result_Clip := 0;
            E.Femme_Result_Sound_Pending := False;
         end if;
         if E.Femme_Reaction_Left = 0 and then M.Active_Clip_Id /= E.Prev_Match_Clip
           and then not Awaiting_Toast
         then
            E.Prev_Match_Clip := M.Active_Clip_Id;
            if M.Active_Clip_Id in 21 .. 32 then
               E.Trick_Sfx_Pulse := U8 (M.Active_Clip_Id - 20);
               if Card_Id'Val (M.Active_Clip_Id - 20) = Card_Heaven_Or_Hell then
                  E.Vfx_Kind := (if M.Last_Coin_Flip_Water then 6 else 7);
                  E.Vfx_Duration := 48;
               else
                  E.Vfx_Kind :=
                    (case Card_Id'Val (M.Active_Clip_Id - 20) is
                        when Card_Bell_Of_Confusion => 1,
                        when Card_Check | Card_Doping | Card_Demons_Blessing => 2,
                        when Card_Breakthrough | Card_Double_Fist | Card_Resetting_Shot => 3,
                        when Card_Cool_Off | Card_Heaven_Or_Hell => 4,
                        when Card_Pukey_Kiss | Card_Bad_Buzz | Card_Demons_Liver => 5,
                        when Card_None => 0);
                  E.Vfx_Duration := 36;
               end if;
               E.Vfx_Slot := U8'Min (4, E.Cursor);
               E.Vfx_Tick := 0;
            end if;
            if M.Active_Clip_Id in 21 | 22 | 29 then
               declare
                  Trick_Clip : constant U32 := 480 + M.Active_Clip_Id;
                  Found : Boolean;
                  Cue : Pak.Video_Cue;
               begin
                  Pak.Lookup_Cue (E.Pak, Pak.Extras_Reel, Trick_Clip, Found, Cue);
                  if Found then
                     One_Shot_Exact (E, U8 (Pak.Extras_Reel), Trick_Clip);
                  else
                     One_Shot_Exact (E, 0, M.Active_Clip_Id);
                  end if;
               end;
            elsif M.Active_Clip_Id in 21 .. 32 then
               One_Shot_Exact (E, 0, M.Active_Clip_Id);
            elsif Is_Cheers_Clip (M.Active_Clip_Id) then
               declare
                  Ch : constant Pak.Fam_Clip_Ref :=
                    Resolve_Fam_Fallback (E, Pak.Fam_Cheers, M, M.Femme_Intox);
               begin
                  if Ch.Clip = 515 then
                     One_Shot_Exact (E, Ch.Reel, Ch.Clip);
                  else
                     One_Shot (E, Ch.Reel, Ch.Clip);
                  end if;
               end;
            elsif M.Active_Clip_Id = 9 then
               declare
                  Yes : constant Pak.Fam_Clip_Ref :=
                    Resolve_Fam_Fallback (E, Pak.Fam_Suggest_Yes, M, M.Femme_Intox);
               begin
                  One_Shot_Exact (E, Yes.Reel, Yes.Clip);
               end;
            elsif M.Active_Clip_Id = 10 and then M.Outcome /= Match.Outcome_Ongoing then
               if E.Victory.Cues.Reaction.Clip_Id = 0 and then Win_Ref.Clip = 0
                 and then E.Overkill_Pending_Ms = 0
                 and then not (M.Outcome in Match.Outcome_Player_Overkill_Win | Match.Outcome_Draw
                               and then U32 (E.One_Shot_Reel) = Pak.Extras_Reel
                               and then E.Video_Timer_Ms > 0)
               then
                  One_Shot (E, 0, 10);
               end if;
            elsif M.Active_Clip_Id /= 0 then
               One_Shot (E, 0, M.Active_Clip_Id);
            end if;
         end if;
         Reel := 0;
         if E.Pause_Page = Menu_Rule_Suggest then
            declare
               Sug : constant Pak.Fam_Clip_Ref :=
                 Resolve_Fam_Fallback (E, Pak.Fam_Suggest, M, M.Femme_Intox);
            begin
               if Sug.Clip /= 0 then
                  Reel := Sug.Reel;
                  Clip := Sug.Clip;
               else
                  Femme_Idle;
               end if;
            end;
         elsif E.PvP.Active_Bluff_Emote /= Bluff_None then
            Clip := 10 + U32 (Bluff_Emote'Pos (E.PvP.Active_Bluff_Emote));
         elsif E.Femme_Reaction_Left > 0 then
            Reel := E.Femme_Reaction_Reel;
            Clip := E.Femme_Reaction_Clip;
            Step_Femme_Reaction (E, Turbo, Resuming);
         elsif E.First_Win_Active and then E.First_Win_Row /= 0 then
            Reel := U8 (Pak.Victory_Reel);
            Clip := E.First_Win_Page.Clip;
         elsif E.Victory.Cues.Reaction.Clip_Id /= 0 and then E.Player_Hand_Left = 0
           and then E.Femme_Reaction_Left = 0
         then
            Reel := U8 (Pak.Victory_Reel);
            if not E.Victory.Started then
               E.Victory.Started := True;
               E.Victory.Ticks_Left :=
                 (E.Victory.Cues.Reaction.End_PTS - E.Victory.Cues.Reaction.Start_PTS) / 16_667 + 1;
            end if;
            Clip := E.Victory.Cues.Reaction.Clip_Id;
            if E.Pause_Page = Menu_Closed and then E.Victory.Ticks_Left > 0 then
               E.Victory.Ticks_Left := E.Victory.Ticks_Left - 1;
            end if;
         elsif Win_Ref.Clip /= 0 and then E.Player_Hand_Left = 0 and then E.Femme_Reaction_Left = 0 then
            Reel := Win_Ref.Reel;
            Clip := Win_Ref.Clip;
         elsif E.Overkill_Pending_Ms > 0 or else (E.Video_Timer_Ms > 0 and then E.One_Shot_Clip /= 0) then
            if E.Overkill_Pending_Ms > 0 then
               E.Video_Timer_Ms := E.Overkill_Pending_Ms;
               E.Overkill_Pending_Ms := 0;
            end if;
            Reel := E.One_Shot_Reel;
            Clip := E.One_Shot_Clip;
         elsif M.Phase = Phase_Match_Over and then M.Outcome = Match.Outcome_Draw
           and then E.Video_Timer_Ms = 0 and then Cue_Exists (E, (U8 (Pak.Extras_Reel), 525))
         then
            Reel := U8 (Pak.Extras_Reel);
            Clip := 525;
         elsif M.Phase = Phase_Lineup_And_Change and then E.Femme_Result_Clip /= 0 then
            Clip := E.Femme_Result_Clip;
            if E.Pause_Page = Menu_Closed and then E.Femme_Result_Sound_Pending then
               Sound (E, Sfx_Cheers);
               E.Femme_Result_Sound_Pending := False;
            end if;
         else
            Femme_Idle;
         end if;
         E.Audio_Stem_Id := (if E.First_Win_Active and then E.First_Win_Row /= 0 and then E.First_Win.Music
           then (if E.First_Win_Row = 1 and then E.First_Win_Delay > 0 then 0 else First_Win_Stem)
           else Pak.Battle_Stem
             (E.Pak, U32 (M.Config.Story_Stage), U32 (M.Femme_Intox),
              Fallback => (if M.Player_Intox * 2 >= Integer'Max (1, M.Player_Max) then 2 else 1)));
      else
         if Bar_Clip /= 0 then
            Reel := U8 (Pak.Bar_Reel);
            Clip := Bar_Clip;
         elsif E.Video_Timer_Ms > 0 and E.One_Shot_Clip /= 0 then
            Reel := E.One_Shot_Reel;
            Clip := E.One_Shot_Clip;
         else
            Reel := 2;
            Clip := 200;
         end if;
         if E.Scene = Scene_Flowchart then
            null;  -- The overlay keeps the soundtrack of the scene it covers.
         elsif E.First_Win_Outro and then E.Pause_Page = Menu_Progress and then E.First_Win.Music then
            E.Audio_Stem_Id := First_Win_Stem;
         elsif E.First_Win_Outro and then E.First_Win_Row = 0 and then E.First_Win_Delay > 0 then
            E.Audio_Stem_Id := 0;
         elsif E.Save.Active.Search_After_Loss and then E.Loss_Stem /= 0 then
            E.Audio_Stem_Id := E.Loss_Stem;
         else
            E.Audio_Stem_Id := Pak.Search_Stem
              (E.Pak, U32 (E.Save.Active.Story_Stage),
               Fallback => (if E.Bar3D.Location = Loc_Bar or else E.Bar_Stem = Original_Bar_Stem
                            then E.Bar_Stem else 2));
         end if;
      end if;
      if E.Pause_Page = Menu_Closed then
         E.Video_Timer_Ms := E.Video_Timer_Ms - U32'Min (16, E.Video_Timer_Ms);
      end if;
      E.Active_Reel_Id := Reel;
      E.Active_Clip_Id := Clip;
   end Select_Video;

   function Direction (Value : C_Float; Previous : in out Integer) return Integer is
      V : constant Float := Float (Value);
      D : constant Integer := (if V < -0.5 then -1 elsif V > 0.5 then 1 else 0);
   begin
      if D = Previous then return 0; end if;
      Previous := D;
      return D;
   end Direction;

   function Menu_Rows (E : Engine_State; Page : Menu_Page) return Positive is
     (case Page is when Menu_Pause => (if E.Has_Ui_Extras then 6 else 5),
                   when Menu_Settings => (if E.Has_Ui_Extras then 8 else 6),
                   when Menu_Audio_Video => 10,
                   when Menu_Difficulty => 4, when Menu_Tips => 17,
                   when Menu_Credits => 1, when Menu_Language => 16, when Menu_Tricks => 10,
                   when Menu_Restore_Error | Menu_Progress | Menu_Trick_Detail | Menu_Closed => 1,
                   when Menu_Extras_Hub => 8, when Menu_Relic_Shop => 5,
                   when Menu_Puzzle_Select => Puzzles.Puzzle_Count + 1, when Menu_Daily_Challenge => 2,
                   when Menu_Custom_Run => 13, when Menu_Endless_Setup | Menu_Party_Setup => 3,
                   when Menu_Trophies => 6,
                   when Menu_Return_To_Title | Menu_Quit | Menu_Search_Offer |
                        Menu_Bad_End_Choice | Menu_Rule_Suggest | Menu_Prologue_Skip => 2);

   function Title_Rows (E : Engine_State) return Positive is
     ((if E.Has_Ui_Extras then 8 else 5) + (if E.Opening_Length > 0 then 1 else 0)
      + (if E.Prologue.Total > 0 then 1 else 0));

   function Menu_Pointer (Row, Action : U8) return U8 is
   begin
      if not Ready then return Not_Ready; end if;
      if Action > Pointer_Resolution'Last then return Invalid_Argument; end if;
      declare
         E renames Pointers.To_Pointer (Engine_Addr).all;
      begin
         if Action in Pointer_Left | Pointer_Right and then
           not ((E.Pause_Page = Menu_Settings and then Row <= (if E.Has_Ui_Extras then 5 else 3))
                or else (E.Pause_Page = Menu_Audio_Video and then Row <= 8)
                or else (E.Pause_Page = Menu_Custom_Run and then Row <= 2)
                or else (E.Pause_Page = Menu_Endless_Setup and then Row = 0)
                or else (E.Pause_Page = Menu_Trophies and then Row <= 4))
         then
            return Invalid_Argument;
         end if;
         if Action in Pointer_Resolution and then
           (E.Pause_Page /= Menu_Settings or else Row /= 3)
         then
            return Invalid_Argument;
         end if;
         if Row = Pointer_No_Row then
            if Action not in Pointer_Focus | Pointer_Back then return Invalid_Argument; end if;
         elsif E.Pause_Page /= Menu_Closed then
            if Natural (Row) >= Menu_Rows (E, E.Pause_Page) then return Invalid_Argument; end if;
            if E.Pause_Page /= Menu_Trick_Detail
              and then (E.Pause_Page /= Menu_Tips or else E.Pause_Cursor < 128)
            then
               E.Pause_Cursor := Row;
            end if;
         elsif E.Scene = Scene_Flowchart then
            if Row > 18 then return Invalid_Argument; end if;
            E.Ui_Cursor := Row;
         elsif E.Key_Talk_Cursor /= 0 then
            if E.Key_Followup.Rows (E.Key_Talk_Cursor).First_Choice = 0 or else Row > 1
              or else Action not in Pointer_Focus | Pointer_Activate
            then
               return Invalid_Argument;
            end if;
            E.Key_Talk_Choice := Row;
         elsif E.Stool_Menu /= 0 then
            declare
               Rows : constant Positive :=
                 (if E.Stool_Menu = 2 then 3 elsif E.Stool_Menu = 4 then 2
                  elsif Stage5_Skip_Can_Advance10 (E) then 4 else 3);
            begin
               if Natural (Row) >= Rows or else Action not in Pointer_Focus | Pointer_Activate then
                  return Invalid_Argument;
               end if;
               E.Ui_Cursor := Row;
            end;
         elsif E.Scene = Scene_Title and then E.Opening_Left = 0 then
            if Natural (Row) >= Title_Rows (E) then return Invalid_Argument; end if;
            E.Ui_Cursor := Row;
         else
            return Invalid_Argument;
         end if;
         E.Pending_Pointer := Action;
      end;
      return OK;
   end Menu_Pointer;

   function Tips_Unlocked_Mask (E : Engine_State) return Unsigned_32 is
      S : OpenReflux.Save.Save_State renames E.Save;
      Mask : Unsigned_32 := 0;
   begin
      if S.Win_Count > 0 then Mask := Mask or 2 ** 0 or 2 ** 9; end if;
      if S.Active.Triptych_Progress > 0 then
         Mask := Mask or 2 ** 1 or 2 ** 8;
      end if;
      if (S.Active.Key_Flags and 3) /= 0 then Mask := Mask or 2 ** 2; end if;
      if E.Bar3D.Bunny_Spots_Mask /= 0 or else S.Active.Room_Visits > 0 then
         Mask := Mask or 2 ** 3;
      end if;
      if S.Earned_Souls_Bitset /= 0 then Mask := Mask or 2 ** 4; end if;
      if S.Goddess_Fragment_Ever_Seen then Mask := Mask or 2 ** 5; end if;
      if S.Player_Level >= 2 then Mask := Mask or 2 ** 6; end if;
      if S.Active.Has_Lost_This_Run then Mask := Mask or 2 ** 7; end if;
      if S.Active.Location = Loc_Restroom or else S.Active.Story_Stage >= 2 or else S.Win_Count > 0 then
         Mask := Mask or 2 ** 10;
      end if;
      if S.Active.Triptych_Progress >= 2 then
         Mask := Mask or 2 ** 11;
      end if;
      if S.Active.Room_Visits > 0 or else S.Lust_Tip then
         Mask := Mask or 2 ** 12;
      end if;
      if S.Earned_Cursed_Count > 0 or else S.Active.Cursed_Count > 0 then
         Mask := Mask or 2 ** 13;
      end if;
      if S.Active.Triptych_Progress = 3 then
         Mask := Mask or 2 ** 14;
      end if;
      if S.Player_Level >= 3 then Mask := Mask or 2 ** 15; end if;
      if (S.Active.Key_Flags and 2) /= 0 then Mask := Mask or 2 ** 16; end if;
      return Mask;
   end Tips_Unlocked_Mask;

   procedure Purchase_Extra_Soul (E : in out Engine_State) is
      B renames E.Bar3D;
      S renames E.Save;
      Id : constant Natural := Natural (E.Extra_Soul_Id);
      Price : constant Natural := Natural (E.Extra_Soul_Price);
   begin
      if E.Extra_Soul_Kind in 1 | 2 | 4 and then Search_Exhausted (S) then
         Sound (E, 4);
         Clear_Extra_Soul_Offer (E);
         return;
      end if;
      if E.Match.Coins < Price then
         Sound (E, 4);
         Clear_Extra_Soul_Offer (E);
         return;
      end if;
      E.Match.Coins := E.Match.Coins - Price;
      if Price > 0 then S.Trophies_Mask := S.Trophies_Mask or Challenges.Trophy_Shop_Spender; end if;
      case E.Extra_Soul_Kind is
         when 1 =>
            S.Virtue_Earned_Mask := S.Virtue_Earned_Mask or Shift_Left (U8'(1), Id - 1);
            B.Earned_Souls_Mask := B.Earned_Souls_Mask or Shift_Left (U64'(1), 40 + Id);
            B.Earned_Virtue_Count := Natural'Min (7, B.Earned_Virtue_Count + 1);
            B.Active_Virtue_Count := Natural'Min (7, B.Active_Virtue_Count + 1);
            S.Stat_Soul_Offer_Id := 0;
            S.Trophies_Mask := S.Trophies_Mask or 8;
         when 2 =>
            B.Earned_Lost_Tier := Natural'Max (B.Earned_Lost_Tier, Id);
            B.Active_Lost_Tier := B.Earned_Lost_Tier;
            B.Earned_Souls_Mask := B.Earned_Souls_Mask or Shift_Left (U64'(1), 37 + Id);
            S.Stat_Soul_Offer_Id := 0;
            S.Trophies_Mask := S.Trophies_Mask or 8;
         when 3 =>
            B.Earned_Cursed_Count := Natural'Max (B.Earned_Cursed_Count, Id);
            B.Active_Cursed_Count := B.Earned_Cursed_Count;
            B.Earned_Souls_Mask := B.Earned_Souls_Mask or Shift_Left (U64'(1), 34 + Id);
            S.Cursed_Offer_Claimed := 1;
            S.Trophies_Mask := S.Trophies_Mask or 8;
         when 4 =>
            S.Next_Round_Soul_Flags := S.Next_Round_Soul_Flags or Shift_Left (U8'(1), Id - 1);
            B.Earned_Souls_Mask := B.Earned_Souls_Mask or Shift_Left (U64'(1), 47 + Id);
            S.Buff_Soul_Offer_Id := 0;
         when others => null;
      end case;
      Sync (E);
      E.Match.Config := Configuration (E);
      E.Match.Player_Max := Effective_Player_Max (E.Match.Config);
      if E.Extra_Soul_Kind in 1 | 2 | 4 then Spend_Search_Use (E); end if;
      Sync_Bar_Extra_Spots (E);
      Bump_Save_Revision (E);
      E.Acquired_Key := 0;
      E.Soul_Tick := 0;
      E.Soul_Drink := 0;
      E.Soul_Grade := 1;
      if E.Soul_Media.Prayer_Ticks > 0 and then E.Has_Player_Drink
        and then E.Hand_Timing.FPS > 0 and then E.Soul_Media.Frames in 1 .. E.Hand_Timing.Drink_Count
        and then E.Soul_Media.Result_Tick * E.Hand_Timing.FPS >= E.Soul_Media.Frames * 60
      then
         E.Soul_Playback := Soul_Praying;
         E.Soul_Sounds := 1;
      else
         E.Soul_Playback := Soul_Result;
         E.Soul_Sounds := 2;
      end if;
   end Purchase_Extra_Soul;

   procedure Handle_V2_Menu (E : in out Engine_State; Page : V2_Menu_Page;
                             Pressed : U32; Dir_X, Dir_Y : Integer) is
      Rows : constant Positive := Menu_Rows (E, Page);
      Confirmed : constant Boolean := (Pressed and Confirm) /= 0;
      Step : constant Integer := (if Dir_X /= 0 then Dir_X elsif Confirmed then 1 else 0);
      S renames E.Save;
      Row : U8;
      Next_Page : Menu_Page;

      procedure Act (Cmd : V2_Command; Arg : U8 := 0) is
      begin
         Try_V2_Action (E, Cmd, Arg);
      end Act;

      procedure Step_Clock is
         Current : Natural := Clock_Options'First;
      begin
         for I in Clock_Options'Range loop
            if Clock_Options (I) = S.Speed_Clock_Sec then
               Current := I;
               exit;
            end if;
         end loop;
         Act (Set_Clock, Clock_Options ((Current + Step) mod Clock_Options'Length));
      end Step_Clock;
   begin
      if (Pressed and Cancel) /= 0 then
         Next_Page := E.V2_Menu_Back;
         Set_V2_Menu (E, Next_Page, Menu_Closed);
         if Next_Page = Menu_Closed and then E.Pitstop_Return_Pending then
            E.Pitstop_Return_Pending := False;
            Start (E);
         end if;
         return;
      end if;
      if Dir_Y /= 0 then
         E.Pause_Cursor := U8 ((Integer (E.Pause_Cursor) + Dir_Y) mod Rows);
         Sound (E, 1);
      end if;
      Row := E.Pause_Cursor;
      if Confirmed and then Natural (Row) = Rows - 1 then
         Next_Page := (if Page = Menu_Extras_Hub then Menu_Closed else E.V2_Menu_Back);
         Set_V2_Menu (E, Next_Page, Menu_Closed);
         if Next_Page = Menu_Closed and then E.Pitstop_Return_Pending then
            E.Pitstop_Return_Pending := False;
            Start (E);
         end if;
         return;
      end if;
      case Page is
         when Menu_Extras_Hub =>
            if Confirmed and then Row <= 6 then
               Set_V2_Menu (E, Menu_Page'Val (Menu_Page'Pos (Menu_Relic_Shop) + Natural (Row)),
                            Menu_Extras_Hub);
            end if;
         when Menu_Relic_Shop =>
            if Confirmed then
               if Row <= 2 then Act (Buy_Relic, Row);
               elsif Row = 3 then Act (Reroll_Shop);
               end if;
            end if;
         when Menu_Puzzle_Select =>
            if Confirmed then Act (Start_Puzzle, Row + 1); end if;
         when Menu_Daily_Challenge =>
            if Confirmed then Act (Start_Daily); end if;
         when Menu_Custom_Run =>
            case Row is
               when 0 =>
                  if Step /= 0 then
                     Act (Set_Ascension, U8 ((Integer (S.Active_Ascension) + Step)
                                               mod (Integer (U8'Min (10, S.Ascension_Unlocked)) + 1)));
                  end if;
               when 1 =>
                  if Step /= 0 then Act (Set_AI, U8 ((Integer (S.Ai_Personality) + Step) mod 4)); end if;
               when 2 =>
                  if Step /= 0 then Step_Clock; end if;
               when 3 .. 10 =>
                  if Confirmed then Act (Toggle_Mutator, Row - 3); end if;
               when 11 =>
                  if Confirmed then Act (Start_Custom); end if;
               when others => null;
            end case;
         when Menu_Endless_Setup =>
            if Row = 0 and then Step /= 0 then Step_Clock;
            elsif Row = 1 and then Confirmed then Act (Start_Endless);
            end if;
         when Menu_Party_Setup =>
            if Confirmed then
               Act (if Row = 0 then Start_Reverse_Boss else Start_Pass_Play);
            end if;
         when Menu_Trophies =>
            if (Confirmed or else Step /= 0) and then Row <= 4 then Act (Set_Shader, Row); end if;
      end case;
   end Handle_V2_Menu;

   procedure Pause_Menu (E : in out Engine_State; Pressed : U32;
                         Dir_X, Dir_Y : Integer; Pointer : U8) is
      Page : constant Menu_Page := E.Pause_Page;
      Rows : constant Positive := Menu_Rows (E, Page);
      Audio_Video_Row : constant U8 := (if E.Has_Ui_Extras then 6 else 4);
      Restored : Boolean;

      function Adjusted (Value : Speed_Setting; Change_By : Integer) return Speed_Setting is
        (Speed_Setting (Integer'Max (0, Integer'Min (2, Integer (Value) + Change_By))));

      function Step_Vol (V : U8; Delta_Step : Integer) return U8 is
        (if Dir_X = 0 and then (Pressed and Confirm) /= 0 and then V = 100 then 0
         else U8 (Integer'Max (0, Integer'Min (100, Integer (V) + Delta_Step * 10))));
   begin
      if Page in V2_Menu_Page then
         Handle_V2_Menu (E, Page, Pressed, Dir_X, Dir_Y);
         return;
      elsif Page = Menu_Search_Offer and then (Pressed and Cancel) /= 0 then
         E.Pause_Page := Menu_Closed;
         Clear_Extra_Soul_Offer (E);
         return;
      elsif Page = Menu_Progress then
         if (Pressed and (Confirm or Cancel)) /= 0 then
            if E.Bad_End_Pending_Choice then
               E.Bad_End_Pending_Choice := False;
               E.Pause_Page := Menu_Bad_End_Choice;
               E.Pause_Cursor := 0;
            else
               E.Pause_Page := Menu_Closed;
            end if;
         end if;
         return;
      elsif Page = Menu_Bad_End_Choice then
         if (Pressed and Cancel) /= 0 then return; end if;
         if Dir_X /= 0 or else Dir_Y /= 0 then E.Pause_Cursor := E.Pause_Cursor xor 1; end if;
         if (Pressed and Confirm) /= 0 then
            declare
               S renames E.Save;
               B renames E.Bar3D;
               To_Title : constant Boolean := E.Pause_Cursor = 1;
            begin
               S.Active := (Difficulty => S.Active.Difficulty, Candles_Left => S.Earned_Candles,
                            Occupied => True, others => <>);
               B := (Bunny_Spots_Mask => B.Bunny_Spots_Mask,
                     Earned_Souls_Mask => S.Earned_Souls_Bitset,
                     Earned_Cursed_Count => S.Earned_Cursed_Count, Earned_Lost_Tier => S.Earned_Lost_Tier,
                     Earned_Candles => S.Earned_Candles, Active_Candles => S.Earned_Candles,
                     Earned_Virtue_Count => S.Earned_Virtue_Count,
                     Darling_Died_Unlocked => S.Darling_Died_Unlocked, others => <>);
               E.Match.Coins := 100;
               E.Search := (others => <>);
               Visit (E, Loc_Bar);
               E.Match.Bag := (others => <>);
               Sync (E);
               Sync_Bar_Extra_Spots (E);
               E.Match := (Config => Configuration (E), Bag => S.Active.Bag,
                           Coins => S.Persistent_Coins, others => <>);
               E.Match.Player_Max := Effective_Player_Max (E.Match.Config);
               if To_Title then E.Scene := Scene_Title; end if;
               E.Pause_Cursor := 0;
            end;
         end if;
         return;
      elsif Page in Menu_Rule_Suggest | Menu_Prologue_Skip then
         if Dir_X /= 0 or else Dir_Y /= 0 then
            E.Pause_Cursor := E.Pause_Cursor xor 1;
            Sound (E, 1);
         end if;
         if Page = Menu_Prologue_Skip then
            if (Pressed and (Confirm or Cancel)) /= 0 then
               declare
                  Skip : constant Boolean := (Pressed and Cancel) = 0 and then E.Pause_Cursor = 0;
               begin
                  E.Pause_Page := Menu_Closed;
                  E.Pause_Cursor := 0;
                  if Skip then Skip_Prologue (E); end if;
               end;
            end if;
         elsif (Pressed and Cancel) /= 0 or else (E.Pause_Cursor = 1 and then (Pressed and Confirm) /= 0) then
            E.Pause_Page := Menu_Closed;
            E.Pause_Cursor := 0;
            declare
               Yes : constant Pak.Fam_Clip_Ref :=
                 Resolve_Fam_Fallback (E, Pak.Fam_Suggest_Yes, E.Match, E.Match.Femme_Intox);
            begin
               One_Shot_Exact (E, Yes.Reel, Yes.Clip);
               E.Prev_Match_Clip := E.Match.Active_Clip_Id;
               Trigger_Rule_Cutin (E);
            end;
         elsif (Pressed and Change) /= 0 or else (E.Pause_Cursor = 0 and then (Pressed and Confirm) /= 0) then
            declare
               Slot : constant Positive :=
                 (if E.Match.Locked_Permanent_Rule then 2 elsif E.Match.Active_Rules (1) /= Rule_None then 1 else 2);
               Swapped : Boolean;
            begin
               Match.Buy_Rule_Swap (E.Match, Slot, E.RNG, Swapped);
               if Swapped then
                  Sound (E, 64);
                  E.Last_Rules := E.Match.Active_Rules;
                  E.Pause_Cursor := 1;
               else
                  Sound (E, 4);
               end if;
            end;
         end if;
         return;
      end if;
      if (Pressed and Cancel) /= 0 then
         if Page = Menu_Trick_Detail then
            E.Pause_Page := Menu_Tricks;
         elsif Page = Menu_Tips then
            if E.Pause_Cursor >= 128 then
               E.Pause_Cursor := E.Pause_Cursor and 127;
            else
               E.Pause_Page := Menu_Pause;
               E.Pause_Cursor := 1;
            end if;
         elsif Page = Menu_Language then
            E.Pause_Page := Menu_Settings;
            E.Pause_Cursor := 5;
         elsif Page = Menu_Audio_Video then
            E.Pause_Page := Menu_Settings;
            E.Pause_Cursor := Audio_Video_Row;
         elsif Page in Menu_Difficulty | Menu_Credits then
            E.Pause_Page := Menu_Closed;
            E.Pause_Cursor := 0;
         else
            E.Pause_Page := (if Page = Menu_Pause or else E.Scene = Scene_Title then Menu_Closed else Menu_Pause);
            E.Pause_Cursor := 0;
         end if;
         return;
      end if;
      if Dir_Y /= 0 and then Page not in Menu_Tricks | Menu_Trick_Detail | Menu_Tips |
        Menu_Language | Menu_Difficulty
      then
         E.Pause_Cursor := U8 ((Integer (E.Pause_Cursor) + Dir_Y) mod Rows);
      end if;
      case Page is
         when Menu_Pause =>
            if (Pressed and Confirm) = 0 then return; end if;
            E.Pause_Page :=
              (if E.Has_Ui_Extras then
                 (case E.Pause_Cursor is
                    when 0 => Menu_Tricks, when 1 => Menu_Tips, when 2 => Menu_Settings,
                    when 3 => Menu_Return_To_Title, when 4 => Menu_Quit, when others => Menu_Closed)
               else
                 (case E.Pause_Cursor is
                    when 0 => Menu_Tricks, when 1 => Menu_Settings,
                    when 2 => Menu_Return_To_Title, when 3 => Menu_Quit, when others => Menu_Closed));
            E.Pause_Cursor := 0;
         when Menu_Tricks =>
            declare
               Column : constant Integer := (Integer (E.Pause_Cursor) mod 5 + Dir_X) mod 5;
               Row : constant Integer := (Integer (E.Pause_Cursor) / 5 + Dir_Y) mod 2;
            begin
               E.Pause_Cursor := U8 (5 * Row + Column);
               if (Pressed and Confirm) /= 0 and then
                 Save.Known_Trick_Rank (E.Save, Trick_Catalog_Order (Trick_Catalog_Index (E.Pause_Cursor))) > 0
               then
                  E.Pause_Page := Menu_Trick_Detail;
               end if;
            end;
         when Menu_Trick_Detail =>
            if (Pressed and Confirm) /= 0 then E.Pause_Page := Menu_Tricks; end if;
         when Menu_Settings =>
            declare
               Step : constant Integer := (if Dir_X /= 0 then Dir_X
                                           elsif (Pressed and Confirm) /= 0 then 1 else 0);
            begin
               case E.Pause_Cursor is
                  when 0 => E.Camera_Speed := Adjusted (E.Camera_Speed, Step);
                  when 1 => E.Walking_Speed := Adjusted (E.Walking_Speed, Step);
                  when 2 =>
                     if Step /= 0 then E.Invert_Camera_Y := not E.Invert_Camera_Y; end if;
                  when 3 =>
                     if Pointer in Pointer_Resolution then
                        E.Render_Resolution := Resolution_Setting (Pointer - Pointer_Resolution_Base);
                     elsif (Pressed and Confirm) /= 0 and then Dir_X = 0 then
                        E.Render_Resolution := Resolution_Setting ((Integer (E.Render_Resolution) + 1) mod 5);
                     elsif Dir_X /= 0 then
                        E.Render_Resolution := Resolution_Setting
                          (Integer'Max (0, Integer'Min (4, Integer (E.Render_Resolution) - Dir_X)));
                     end if;
                  when others =>
                     if E.Has_Ui_Extras and then E.Pause_Cursor = 4 then
                        if Step /= 0 and then E.Scene = Scene_Title then
                           E.Save.Mode := (if E.Save.Mode = Classic_101 then Reflux_Extended else Classic_101);
                           E.RNG.Mode := E.Save.Mode;
                        end if;
                     elsif E.Has_Ui_Extras and then E.Pause_Cursor = 5 then
                        if Dir_X /= 0 then
                           E.Language_Index := U8 ((Integer (E.Language_Index) + Dir_X) mod 16);
                        elsif (Pressed and Confirm) /= 0 then
                           E.Pause_Page := Menu_Language;
                           E.Pause_Cursor := E.Language_Index;
                        end if;
                     elsif (Pressed and Confirm) /= 0 then
                        if E.Pause_Cursor = Audio_Video_Row then
                           E.Pause_Page := Menu_Audio_Video;
                        else
                           E.Pause_Page := (if E.Scene = Scene_Title then Menu_Closed else Menu_Pause);
                        end if;
                        E.Pause_Cursor := 0;
                     end if;
               end case;
            end;
         when Menu_Audio_Video =>
            declare
               Step : constant Integer := (if Dir_X /= 0 then Dir_X
                                           elsif (Pressed and Confirm) /= 0 then 1 else 0);
            begin
               case E.Pause_Cursor is
                  when 0 => E.Master_Volume := Step_Vol (E.Master_Volume, Step);
                  when 1 => E.Bgm_Volume := Step_Vol (E.Bgm_Volume, Step);
                  when 2 => E.Sfx_Volume := Step_Vol (E.Sfx_Volume, Step);
                  when 3 => E.Voice_Volume := Step_Vol (E.Voice_Volume, Step);
                  when 4 =>
                     if Step /= 0 then E.Fullscreen_Enabled := not E.Fullscreen_Enabled; end if;
                  when 5 =>
                     if Step /= 0 then E.Bloom_Enabled := not E.Bloom_Enabled; end if;
                  when 6 =>
                     if Step /= 0 then E.Rumble_Enabled := not E.Rumble_Enabled; end if;
                  when 7 =>
                     if Step /= 0 then E.Show_Fps := not E.Show_Fps; end if;
                  when 8 =>
                     if Step /= 0 then E.Room_Reverb := not E.Room_Reverb; end if;
                  when 9 =>
                     if (Pressed and Confirm) /= 0 then
                        E.Pause_Page := Menu_Settings;
                        E.Pause_Cursor := Audio_Video_Row;
                     end if;
                  when others => null;
               end case;
            end;
         when Menu_Difficulty =>
            if Dir_Y /= 0 then
               E.Pause_Cursor := U8 ((Integer (E.Pause_Cursor) + Dir_Y) mod 4);
            end if;
            if Dir_X /= 0 then
               if E.Pause_Cursor <= 1 then
                  E.Pause_Cursor := 1 - E.Pause_Cursor;
               elsif E.Pause_Cursor in 2 .. 3 then
                  E.Pause_Cursor := 5 - E.Pause_Cursor;
               end if;
            end if;
            if (Pressed and Confirm) /= 0 then
               case E.Pause_Cursor is
                  when 0 =>
                     E.Save.Active.Difficulty := Diff_Straight;
                     E.Pause_Cursor := 2;
                  when 1 =>
                     E.Save.Active.Difficulty := Diff_Strong;
                     E.Pause_Cursor := 2;
                  when 2 =>
                     E.Pause_Page := Menu_Closed;
                     E.Pause_Cursor := 0;
                     E.Fresh_Starter := False;
                     if E.Prologue.Total > 0 and then E.Prologue_Next = 1 then
                        Start_Prologue (E, Second => False, Replay => False);
                     else
                        Visit (E, E.Bar3D.Location);
                     end if;
                  when others =>
                     E.Pause_Page := Menu_Closed;
                     E.Pause_Cursor := 0;
               end case;
            end if;
         when Menu_Tips =>
            if E.Pause_Cursor >= 128 then
               if (Pressed and Confirm) /= 0 then E.Pause_Cursor := E.Pause_Cursor and 127; end if;
            else
               if Dir_X /= 0 then
                  E.Pause_Cursor := U8 ((Integer (E.Pause_Cursor) + Dir_X) mod 17);
               end if;
               if Dir_Y /= 0 then
                  E.Pause_Cursor := U8 (Integer'Max (0, Integer'Min (16, Integer (E.Pause_Cursor) + Dir_Y * 3)));
               end if;
               if (Pressed and Confirm) /= 0
                 and then (Tips_Unlocked_Mask (E) and Shift_Left (Unsigned_32'(1), Natural (E.Pause_Cursor))) /= 0
               then
                  E.Pause_Cursor := E.Pause_Cursor or 128;
               end if;
            end if;
         when Menu_Credits =>
            if (Pressed and Confirm) /= 0 then
               E.Pause_Page := Menu_Closed;
               E.Pause_Cursor := 0;
            end if;
         when Menu_Language =>
            if Dir_X /= 0 then
               E.Pause_Cursor := U8 ((Integer (E.Pause_Cursor) + Dir_X) mod 16);
            end if;
            if Dir_Y /= 0 then
               E.Pause_Cursor := U8 (Integer'Max (0, Integer'Min (15, Integer (E.Pause_Cursor) + Dir_Y * 3)));
            end if;
            if (Pressed and Confirm) /= 0 then
               E.Language_Index := E.Pause_Cursor;
               E.Pause_Page := Menu_Settings;
               E.Pause_Cursor := 5;
            end if;
         when Menu_Search_Offer =>
            if (Pressed and Confirm) = 0 then return; end if;
            if E.Extra_Soul_Kind /= 0 then
               if E.Pause_Cursor = 0 then
                  Purchase_Extra_Soul (E);
               else
                  Clear_Extra_Soul_Offer (E);
               end if;
            elsif E.Chosen_Key /= 0 then
               if E.Pause_Cursor = 0 and then Ready_Key (E) = E.Chosen_Key then
                  E.Save.Active.Key_Flags := E.Save.Active.Key_Flags or Key_Flag (E.Chosen_Key);
                  Bump_Save_Revision (E);
                  E.Bar3D.Earned_Souls_Mask := E.Bar3D.Earned_Souls_Mask or Key_Soul (E.Chosen_Key);
                  Sync (E);
                  E.Match.Config := Configuration (E);
                  E.Acquired_Key := E.Chosen_Key;
                  E.Soul_Tick := 0;
                  if E.Key_Media (E.Chosen_Key).Ticks > 0 and then E.Has_Player_Drink
                    and then E.Hand_Timing.FPS > 0 and then E.Soul_Media.Frames in 1 .. E.Hand_Timing.Drink_Count
                    and then E.Soul_Media.Result_Tick * E.Hand_Timing.FPS >= E.Soul_Media.Frames * 60
                  then
                     E.Soul_Playback := Soul_Praying;
                  else
                     E.Soul_Playback := Soul_Result;
                     E.Soul_Sounds := 2;
                  end if;
               end if;
               E.Chosen_Key := 0;
            elsif E.Pause_Cursor = 0 and then Is_Reference_Search (E) and then E.Search_Focus > 0 then
               if Search_Exhausted (E.Save) then
                  Sound (E, 4);
                  E.Pause_Page := Menu_Closed;
                  return;
               end if;
               declare
                  Item renames E.Search.Offers (E.Search_Focus);
                  A renames E.Save.Active;
                  Unique : constant Boolean := Item.Rank /= Search_Reference.Boost_Rank;
                  Bits : constant U64 := Search_Reference.Unlock (Item.Drink, Item.Rank);
                  Purchased : Boolean;
               begin
                  if (Search_Reference.Taken (A.Stored_Search, E.Bar3D.Earned_Souls_Mask) and Bits) /= 0 then
                     return;
                  end if;
                  Bar3D.Purchase_Soul (E.Bar3D, Item.Drink * 5 + Item.Rank - 1,
                                       Item.Price, E.Match.Coins, Purchased, Unique);
                  if not Purchased then
                     Sound (E, 4);
                     return;
                  end if;
                  Spend_Search_Use (E);
                  Sync_Bar_Extra_Spots (E);
                  if Unique then
                     A.Souls_Swallowed := A.Souls_Swallowed or Bits;
                     if Item.Upgrade /= Card_None then
                        E.Save.Soul_Trick_Ranks (Item.Upgrade) :=
                          Card_Tier'Max (Item.Rank, E.Save.Soul_Trick_Ranks (Item.Upgrade));
                        Bump_Save_Revision (E);
                     end if;
                  else
                     Search_Reference.Queue_Boost (A.Stored_Search, Item.Drink);
                  end if;
                  E.Search_Focus := 0;
                  Sync (E);
                  E.Match.Config := Configuration (E);
                  if E.Soul_Media.Prayer_Ticks > 0 and then E.Has_Player_Drink
                    and then E.Hand_Timing.FPS > 0 and then E.Soul_Media.Frames <= E.Hand_Timing.Drink_Count
                    and then E.Soul_Media.Result_Tick * E.Hand_Timing.FPS >= E.Soul_Media.Frames * 60
                  then
                     E.Soul_Playback := Soul_Praying;
                     E.Soul_Drink := Item.Drink;
                     E.Soul_Grade := Item.Rank;
                     E.Soul_Tick := 0;
                     E.Soul_Sounds := 1;
                  end if;
               end;
            end if;
            E.Pause_Page := Menu_Closed;
         when Menu_Return_To_Title | Menu_Quit =>
            if (Pressed and Confirm) = 0 then return; end if;
            if E.Pause_Cursor = 0 then
               E.Pause_Page := Menu_Pause;
            elsif Page = Menu_Return_To_Title then
               Leave_V2_Run (E);
               Restore (E, Restored);
               if Restored then
                  E.Scene := Scene_Title;
               else
                  E.Pause_Page := Menu_Restore_Error;
               end if;
            else
               E.Pause_Page := Menu_Closed;
               E.Ui_Flags := E.Ui_Flags or 128;
            end if;
            E.Pause_Cursor := 0;
         when Menu_Restore_Error =>
            if (Pressed and Confirm) /= 0 then E.Pause_Page := Menu_Pause; end if;
         when Menu_Closed | Menu_Progress | Menu_Bad_End_Choice | Menu_Rule_Suggest | Menu_Prologue_Skip |
              V2_Menu_Page =>
            null;
      end case;
   end Pause_Menu;

   procedure Step_Soul_Acquisition (E : in out Engine_State; Pressed : U32) is
   begin
      case E.Soul_Playback is
         when Soul_Praying =>
            E.Soul_Tick := E.Soul_Tick + 1;
            if E.Acquired_Key = 0 then
               if E.Soul_Tick >= E.Soul_Media.Prayer_Ticks then E.Soul_Playback := Soul_Ready; end if;
            else
               if E.Soul_Tick = E.Key_Media (E.Acquired_Key).Sound_Delay then
                  E.Soul_Sounds := Shift_Left (U8'(1), E.Acquired_Key + 1);
               end if;
               if E.Soul_Tick >= E.Key_Media (E.Acquired_Key).Ticks then E.Soul_Playback := Soul_Ready; end if;
            end if;
         when Soul_Ready =>
            if (Pressed and (Confirm or Interact)) /= 0 then
               E.Soul_Playback := Soul_Drinking;
               E.Soul_Tick := 0;
            end if;
         when Soul_Drinking =>
            E.Soul_Tick := E.Soul_Tick + 1;
            if E.Soul_Tick = E.Soul_Media.Sip_Tick then Sound (E, Sfx_Drink); end if;
            if E.Soul_Tick = E.Soul_Media.Result_Tick then
               if E.Acquired_Key /= 0 and then E.Key_Reveal.Cue_Delay > 0 then
                  E.Soul_Playback := Soul_Key_Gap;
                  E.Soul_Tick := 0;
               else
                  E.Soul_Playback := Soul_Result;
                  E.Soul_Sounds := (if E.Acquired_Key = 0 then 2 else 16);
               end if;
            end if;
         when Soul_Key_Gap =>
            E.Soul_Tick := E.Soul_Tick + 1;
            if E.Soul_Tick = E.Key_Reveal.Sound_Delay then E.Soul_Sounds := 32; end if;
            if E.Soul_Tick = E.Key_Reveal.Cue_Delay then
               E.Soul_Tick := 0;
               E.Soul_Playback := Soul_Key_Reveal;
            end if;
         when Soul_Key_Reveal =>
            if E.Soul_Tick < E.Key_Reveal.Picture_Tick + E.Key_Reveal.Picture_Fade then
               E.Soul_Tick := E.Soul_Tick + 1;
               if E.Soul_Tick = E.Key_Reveal.Picture_Tick then E.Soul_Sounds := 64; end if;
            elsif (Pressed and (Confirm or Interact or Cancel)) /= 0 then
               E.Soul_Playback := Soul_Result;
               E.Soul_Sounds := 16;
            end if;
         when Soul_Result =>
            if (Pressed and (Confirm or Interact or Cancel)) /= 0 then
               E.Soul_Playback := Soul_Inactive;
               Clear_Extra_Soul_Offer (E);
               if E.Acquired_Key /= 0 and then E.Key_Followup.First (E.Acquired_Key) /= 0 then
                  E.Key_Talk_First := E.Key_Followup.First (E.Acquired_Key);
                  if E.Key_Followup.Intro.Fade_Out = 0 then
                     Set_Key_Talk_Row (E, E.Key_Talk_First);
                  else
                     E.Bar_Dialogue_Open := True;
                     Start_Key_Talk_Fade (E, Talk_Enter, E.Key_Talk_First);
                  end if;
               end if;
               E.Acquired_Key := 0;
            end if;
         when Soul_Inactive => null;
      end case;
   end Step_Soul_Acquisition;

   procedure Step_Player_Hand (E : in out Engine_State) is
      Drink : constant U32 := Player_Drink_Duration (E);
   begin
      if E.Player_Hand_Left = 0 then return; end if;
      E.Player_Hand_Left := E.Player_Hand_Left - 1;
      if not E.Has_Round_Results and then E.Player_Hand_Left = E.Player_Toast_Start
        and then E.Player_Toast_Start > Drink
      then
         Sound (E, Sfx_Cheers);
      elsif E.Player_Hand_Left = Drink - E.Hand_Timing.Sound_Ticks then
         Sound (E, Sfx_Drink);
      end if;
   end Step_Player_Hand;

   function Tick_60Hz (Input_Ptr, Render_Ptr : System.Address) return Unsigned_8 is
     (Tick_Frame (Input_Ptr, Render_Ptr, 1.0 / 60.0));

   function Tick_Frame (Input_Ptr, Render_Ptr : System.Address; Bar_Walk_DT : C_Float) return Unsigned_8 is
      Input : Input_Frame with Import, Address => Input_Ptr;
      Render : Render_State with Import, Address => Render_Ptr;
      Pressed : U32;
      Done, Found : Boolean;
      Cue : Pak.Video_Cue;
      Reel : U8;
      Clip : U32;
      Ratio : Float;
   begin
      if not Ready then return Not_Ready; end if;
      if Input_Ptr = System.Null_Address or else Render_Ptr = System.Null_Address
        or else not (Bar_Walk_DT in 0.0 .. 0.1)
      then
         return Invalid_Argument;
      end if;
      declare
         E renames Pointers.To_Pointer (Engine_Addr).all;
         M renames E.Match;
         B renames E.Bar3D;
         Slot : constant Tray_Slot := Integer'Min (M.Tray_Count, Integer (Input.Cursor_Slot) + 1);
         Axis_X : constant Integer := Direction (Input.Move_X, E.Prev_Dir_X);
         Axis_Y : constant Integer := Direction (Input.Move_Y, E.Prev_Dir_Y);
         Pointer : constant U8 := E.Pending_Pointer;
         Dir_X : constant Integer := (if Pointer = Pointer_Left then -1
                                     elsif Pointer = Pointer_Right then 1
                                     elsif Pointer /= Pointer_Focus then 0 else Axis_X);
         Dir_Y : constant Integer := (if Pointer /= Pointer_Focus then 0 else Axis_Y);
         Turbo : constant Boolean := Input.Turbo_Hold /= 0;
         Opening_Was_Playing : constant Boolean := E.Opening_Left > 0;
         Old_Ending : constant U8 := E.Selected_Ending;
         Was_Paused : constant Boolean := E.Pause_Page /= Menu_Closed;
         Old_Phase : constant Match_Phase := M.Phase;
         Old_Outcome : constant Match.Match_Outcome := M.Outcome;
         Old_Rules : constant Match.Rule_Slots := M.Active_Rules;
         use type Match.Rule_Slots;
      begin
         E.Sfx_Event_Mask := 0;
         E.Ending_Sfx_Pulse := 0;
         E.Trick_Sfx_Pulse := 0;
         E.Soul_Sounds := 0;
         E.Reaction_Voice_Id := 0;
         Pressed := Input.Buttons_Pressed and not E.Prev_Buttons;
         E.Prev_Buttons := Input.Buttons_Pressed;
         E.Pending_Pointer := Pointer_Focus;
         if Pointer = Pointer_Activate then Pressed := Pressed or Confirm;
         elsif Pointer = Pointer_Back then Pressed := Pressed or Cancel; end if;
         E.Cursor := Input.Cursor_Slot;
         E.Tick_Counter := E.Tick_Counter + 1;
         if (Pressed and Confirm) /= 0 or else Pointer in Pointer_Resolution then Sound (E, 2); end if;
         if (Pressed and Cancel) /= 0 then Sound (E, 4); end if;
         if E.Pause_Page = Menu_Closed and then E.Scene = Scene_Tabletop
           and then E.Video_Timer_Ms > 0
           and then (E.One_Shot_Clip in 21 .. 32
                     or else (U32 (E.One_Shot_Reel) = Pak.Extras_Reel
                              and then E.One_Shot_Clip in 501 | 502 | 509))
           and then ((Pressed and Cancel) /= 0
                     or else (E.One_Shot_Clip = 32 and then (Pressed and Confirm) /= 0))
         then
            E.Video_Timer_Ms := 0;
            if E.One_Shot_Clip = 32 then
               Pressed := Pressed and not Confirm;
            end if;
            E.One_Shot_Clip := 0;
            Pressed := Pressed and not Cancel;
         end if;
         if Old_Ending /= 0 then
            if (Pressed and Cancel) /= 0 then
               E.Selected_Ending := 0;
            elsif E.Endings.Count = 11 and then Old_Ending in 1 .. 11 then
               declare
                  H renames E.Endings.Headers (Natural (Old_Ending));
                  Last_Idx : constant Unsigned_16 := H.First_Page + H.Page_Count - 1;
                  Advance : Boolean := (Pressed and Confirm) /= 0;
               begin
                  if (E.Ending_Page.Flags and 2) /= 0 and then E.Ending_Ticks_Left > 0 then
                     declare
                        Step : constant U32 := (if Turbo then 4 else 1);
                     begin
                        E.Ending_Ticks_Left := E.Ending_Ticks_Left - U32'Min (Step, E.Ending_Ticks_Left);
                     end;
                     Advance := Advance or else E.Ending_Ticks_Left = 0;
                  end if;
                  if Advance then
                     if E.Ending_Page_Idx < Last_Idx then
                        Enter_Ending_Page (E, E.Ending_Page_Idx + 1);
                     else
                        E.Selected_Ending := 0;
                     end if;
                  end if;
               end;
            elsif (Pressed and Confirm) /= 0 then
               E.Selected_Ending := 0;
            end if;
            if E.Selected_Ending = 0 then
               if E.Scene = Scene_Flowchart then E.Audio_Stem_Id := E.Ending_Return_Stem; end if;
               if E.Has_Ui_Extras and then E.Ending_From_Loss then
                  E.Pause_Page := Menu_Progress;
                  E.Pause_Cursor := 0;
                  E.Bad_End_Pending_Choice := True;
               end if;
               E.Ending_From_Loss := False;
               Reset_Ending_Playback (E);
            end if;
         elsif E.Pause_Page /= Menu_Closed then
            if E.PvP.Connected_Mask /= 0 then
               if E.Pause_Page = Menu_Search_Offer then Clear_Extra_Soul_Offer (E); end if;
               E.Pause_Page := Menu_Closed;
            else
               Pause_Menu (E, Pressed, Dir_X, Dir_Y, Pointer);
            end if;
         elsif E.Restroom_Pitstop_Open then
            Cycle (E, Dir_Y, 3);
            if (Pressed and Confirm) /= 0 then
               Try_V2_Action (E, Pitstop_Choice, E.Ui_Cursor + 1);
            end if;
         elsif E.Scene = Scene_Tabletop and then E.Run_Kind = 6 and then E.Pass_Play_Turn in 1 | 3 then
            if (Pressed and Confirm) /= 0 then Try_V2_Action (E, Pass_Play_Ready); end if;
         elsif E.Scene = Scene_Tabletop and then E.Run_Kind = 1 and then E.Puzzle_Status in 1 | 2 then
            if (Pressed and Cancel) /= 0 then
               Leave_V2_Run (E);
               Visit (E, E.Save.Active.Location);
               E.Match := (Config => Configuration (E), Bag => E.Save.Active.Bag,
                           Coins => E.Save.Persistent_Coins, others => <>);
               E.Scene := Scene_Title;
               Set_V2_Menu (E, Menu_Puzzle_Select, Menu_Extras_Hub);
            elsif (Pressed and Confirm) /= 0 then
               if E.Puzzle_Status = 2 then
                  Start_V2_Run (E, 1);
               elsif E.Puzzle_Idx < U8 (Puzzles.Puzzle_Count) then
                  E.Puzzle_Idx := E.Puzzle_Idx + 1;
                  Start_V2_Run (E, 1);
               else
                  Leave_V2_Run (E);
                  Visit (E, E.Save.Active.Location);
                  E.Match := (Config => Configuration (E), Bag => E.Save.Active.Bag,
                              Coins => E.Save.Persistent_Coins, others => <>);
                  E.Scene := Scene_Title;
                  Set_V2_Menu (E, Menu_Puzzle_Select, Menu_Extras_Hub);
               end if;
            end if;
         elsif E.Scene = Scene_Bar3D and then E.First_Win_Outro
           and then E.First_Win_Row = 0 and then E.First_Win_Delay > 0
         then
            null;  -- The installed search transition waits before enabling player control.
         elsif (Pressed and Cancel) /= 0
           and then E.Soul_Playback /= Soul_Result and then E.Key_Talk_Transition = Talk_Steady
           and then E.Scene in Scene_Tabletop | Scene_Bar3D | Scene_Restroom3D | Scene_Room3D
           and then not E.Mirror_Open and then not E.Bar_Dialogue_Open and then E.Stool_Menu = 0
           and then E.PvP.Connected_Mask = 0
         then
            E.Pause_Page := Menu_Pause;
            E.Pause_Cursor := 0;
         elsif E.Soul_Playback /= Soul_Inactive then
            Step_Soul_Acquisition (E, Pressed);
         elsif E.Scene = Scene_Flowchart then
            if Dir_Y < 0 then
               E.Ui_Cursor := (if E.Ui_Cursor < 8 then 16 elsif E.Ui_Cursor < 12 then 0
                               else E.Ui_Cursor - 4);
               Sound (E, 1);
            elsif Dir_Y > 0 then
               E.Ui_Cursor := (if E.Ui_Cursor < 8 then 8 elsif E.Ui_Cursor < 15
                               then U8'Min (18, E.Ui_Cursor + 4) else 0);
               Sound (E, 1);
            end if;
            if E.Ui_Cursor < 8 then
               Cycle (E, Dir_X, 8);
            elsif Dir_X /= 0 then
               E.Ui_Cursor := 8 + U8 ((Integer (E.Ui_Cursor) - 8 + Dir_X) mod 11);
               Sound (E, 1);
            end if;
            if (Pressed and (Cancel or Flowchart)) /= 0 then
               E.Scene := E.Previous;
               E.Ui_Cursor := 0;
            elsif (Pressed and Confirm) /= 0 then
               if E.Ui_Cursor < 8 then
                  if Load_Snapshot (E.Ui_Cursor) /= OK then Sound (E, 4); end if;
               else
                  declare
                     End_Id : constant U8 := E.Ui_Cursor - 7;
                  begin
                     if (E.Save.Endings_Unlocked_Mask and Shift_Left (Unsigned_16'(1), Natural (End_Id - 1))) /= 0
                     then
                        E.Ending_Return_Stem := E.Audio_Stem_Id;
                        E.Selected_Ending := End_Id;
                     else
                        Sound (E, 4);
                     end if;
                  end;
               end if;
            end if;
         elsif E.Scene = Scene_Painting then
            Step_Painting (E, Pressed);
         elsif E.Scene = Scene_Prologue and then E.Has_Ui_Extras and then (Pressed and Cancel) /= 0 then
            E.Pause_Page := Menu_Prologue_Skip;
            E.Pause_Cursor := 0;
         elsif E.Scene = Scene_Prologue then
            if E.Prologue_Fade_Left > 0 then
               E.Prologue_Fade_Left := E.Prologue_Fade_Left - 1;
               declare
                  Left : constant Integer := Integer (E.Prologue_Fade_Left);
                  Total : constant Integer := Integer (E.Prologue_Page.Fade_Ticks);
               begin
                  E.Prologue_Blackout := U8 ((Left * Integer (E.Prologue_Fade_Start)
                    + (Total - Left) * Integer (E.Prologue_Page.Blackout)) / Total);
               end;
            end if;
            if E.Prologue_Page.Ticks > 1 then
               E.Prologue_Page.Ticks := E.Prologue_Page.Ticks - 1;
            end if;
            if E.Prologue_Reveal_Left > 0 then
               E.Prologue_Reveal_Left := E.Prologue_Reveal_Left - 1;
               if (Pressed and Confirm) /= 0 then
                  E.Prologue_Reveal_Left := 0;
                  Pressed := Pressed and not Confirm;
               end if;
            end if;
            if (Pressed and Cancel) /= 0 or else
              ((Pressed and Confirm) /= 0 or else
               (E.Prologue_Page.Ticks = 1 and then E.Prologue_Reveal_Left = 0))
            then
               if (Pressed and Cancel) = 0 and then E.Prologue_Row < E.Prologue_End then
                  Read_Prologue_Row (E, E.Prologue_Row + 1);
               else
                  Skip_Prologue (E);
               end if;
            end if;
         elsif E.Scene = Scene_Prologue_Walk then
            declare
               use Bar3D;
               Walk renames E.Prologue_Walk;
               Before_X : constant Float := B.Pos_X;
               Before_Z : constant Float := B.Pos_Z;
               Wall : constant Obstacle := (Min_X => Walk.Wall (0), Max_X => Walk.Wall (1),
                                            Min_Z => Walk.Wall (2), Max_Z => Walk.Wall (3));
            begin
               Step_Movement (B, Float (Input.Move_X), Float (Input.Move_Y),
                              Float (Input.Look_Yaw_Delta) * Camera_Scale (E.Camera_Speed),
                              Float (Input.Look_Pitch_Delta) * Camera_Scale (E.Camera_Speed) *
                                (if E.Invert_Camera_Y then -1.0 else 1.0),
                              1.0 / 60.0, E.Furniture,
                              Walking_Scale (E.Walking_Speed) *
                                (if E.Navigation.Cells /= System.Null_Address then E.Navigation.Walk_Speed else 1.0),
                              E.Navigation, Float (Bar_Walk_DT), Wall);
               if B.Pos_X /= Before_X or else B.Pos_Z /= Before_Z then
                  E.Prologue_Walk_Hint := False;
               end if;
               B.Pos_Y := Walk.Y;
               if (Pressed and Cancel) /= 0 or else
                 (B.Pos_X in Walk.Trigger (0) .. Walk.Trigger (1) and then
                  B.Pos_Z in Walk.Trigger (2) .. Walk.Trigger (3))
               then
                  Start_Prologue (E, Second => True, Replay => E.Prologue_Replay);
               end if;
            end;
         elsif (Pressed and Flowchart) /= 0 and E.Opening_Left = 0 and E.Stool_Menu = 0 then
            E.Previous := E.Scene;
            E.Scene := Scene_Flowchart;
            E.Ui_Cursor := 0;
         elsif E.Scene = Scene_Title then
            if E.Opening_Left > 0 then
               if (Pressed and (Confirm or Cancel)) /= 0 then
                  E.Opening_Left := 0;
               else
                  E.Opening_Left := E.Opening_Left - 1;
               end if;
            else
               Cycle (E, Dir_Y, Title_Rows (E));
            end if;
            if E.Opening_Left = 0 and (Pressed and Confirm) /= 0
              and not Opening_Was_Playing
            then
               if E.Has_Ui_Extras then
                  declare
                     Settings_Row : constant U8 := 4 + (if E.Opening_Length > 0 then 1 else 0)
                       + (if E.Prologue.Total > 0 then 1 else 0);
                  begin
                     if E.Ui_Cursor = Settings_Row then
                        E.Pause_Cursor := 0;
                        E.Pause_Page := Menu_Settings;
                     elsif E.Ui_Cursor = Settings_Row + 1 then
                        E.Pause_Cursor := 0;
                        E.Pause_Page := Menu_Credits;
                     elsif E.Ui_Cursor = Settings_Row + 2 then
                        E.Pause_Cursor := 0;
                        E.V2_Menu_Back := Menu_Closed;
                        E.Pause_Page := Menu_Extras_Hub;
                     elsif E.Ui_Cursor > Settings_Row then
                        E.Ui_Flags := E.Ui_Flags or 128;
                     else
                        case E.Ui_Cursor is
                           when 0 =>
                              E.Fresh_Starter := False;
                              if E.Prologue.Total > 0 and then E.Prologue_Next = 1 then
                                 Start_Prologue (E, Second => False, Replay => False);
                              else
                                 Visit (E, B.Location);
                              end if;
                           when 1 =>
                              E.Pause_Page := Menu_Difficulty;
                              E.Pause_Cursor := (if E.Save.Active.Difficulty = Diff_Strong then 1 else 0);
                           when 2 =>
                              E.Save.Active.Story_Stage := 5;
                              E.Save.Active.Round_Index := 0;
                              E.Fresh_Starter := False;
                              E.Prologue_Next := 0;
                              Start (E);
                           when 3 =>
                              E.Previous := Scene_Title;
                              E.Scene := Scene_Flowchart;
                              E.Ui_Cursor := 0;
                           when 4 =>
                              if E.Opening_Length > 0 then
                                 E.Opening_Left := E.Opening_Length;
                              else
                                 Start_Prologue (E, Second => False, Replay => True);
                              end if;
                           when 5 =>
                              Start_Prologue (E, Second => False, Replay => True);
                           when others => E.Ui_Flags := E.Ui_Flags or 128;
                        end case;
                     end if;
                  end;
               else
                  declare
                     Settings_Row : constant U8 := 3 + (if E.Opening_Length > 0 then 1 else 0)
                       + (if E.Prologue.Total > 0 then 1 else 0);
                  begin
                     if E.Ui_Cursor = Settings_Row then
                        E.Pause_Cursor := 3;
                        E.Pause_Page := Menu_Settings;
                     elsif E.Ui_Cursor > Settings_Row then
                        E.Ui_Flags := E.Ui_Flags or 128;
                     else
                        case E.Ui_Cursor is
                           when 0 =>
                              E.Fresh_Starter := False;
                              if E.Prologue.Total > 0 and then E.Prologue_Next = 1 then
                                 Start_Prologue (E, Second => False, Replay => False);
                              else
                                 Visit (E, B.Location);
                              end if;
                           when 1 =>
                              E.Save.Mode := (if E.Save.Mode = Classic_101 then Reflux_Extended else Classic_101);
                              E.RNG.Mode := E.Save.Mode;
                           when 2 =>
                              E.Previous := Scene_Title;
                              E.Scene := Scene_Flowchart;
                              E.Ui_Cursor := 0;
                           when 3 =>
                              if E.Opening_Length > 0 then
                                 E.Opening_Left := E.Opening_Length;
                              elsif E.Prologue.Total > 0 then
                                 Start_Prologue (E, Second => False, Replay => True);
                              else
                                 E.Ui_Flags := E.Ui_Flags or 128;
                              end if;
                           when 4 =>
                              if E.Opening_Length > 0 and then E.Prologue.Total > 0 then
                                 Start_Prologue (E, Second => False, Replay => True);
                              else
                                 E.Ui_Flags := E.Ui_Flags or 128;
                              end if;
                           when others => E.Ui_Flags := E.Ui_Flags or 128;
                        end case;
                     end if;
                  end;
               end if;
            end if;
         elsif E.Scene = Scene_Tabletop and then E.PvP.Connected_Mask = 0
           and then (E.Player_Hand_Left > 0 or else E.Femme_Reaction_Left > 0)
         then
            Step_Player_Hand (E);
         elsif E.Scene = Scene_Tabletop and then E.Rule_Modal_Pending
           and then E.PvP.Connected_Mask = 0 and then M.Phase = Phase_Lineup_And_Change
         then
            null;  -- Keep the lineup available until the rule cut-in finishes.
         elsif E.Scene = Scene_Tabletop and then M.Phase /= Phase_Match_Over
           and then (E.Reverse_Boss_Active or else (E.Run_Kind = 6 and then E.Pass_Play_Turn = 2))
         then
            Step_Player_Hand (E);
            for I in 1 .. 4 loop
               if (Pressed and Shift_Left (U32'(1), I + 7)) /= 0 then
                  E.PvP.Active_Bluff_Emote := Bluff_Emote'Val (I);
               end if;
            end loop;
            if M.Rule_Draft_Pending then
               E.Ui_Cursor := E.Ui_Cursor mod 3;
               Cycle (E, Dir_Y, 3);
               if (Pressed and Confirm) /= 0 then
                  Match.Apply_PvP_Rule_Choice (M, Natural (E.Ui_Cursor) + 1, E.RNG, Done);
               end if;
            elsif M.Phase = Phase_Resolution_And_Rules then
               M.Hover_Slot := Slot;
               if (Pressed and Confirm) /= 0 then
                  Match.Apply_PvP_Glass_Choice (M, Slot, Done);
                  if Done then Match.Step_Femme_Turn (M, E.RNG, E.Hand_Timing.Strong_Min); end if;
               end if;
            end if;
            if E.Reverse_Boss_Active and then M.Outcome = Match.Outcome_Ongoing
              and then M.Phase in Phase_Lineup_And_Change | Phase_Prep_Cards | Phase_Glass_Pick
            then
               E.Challenger_Timer := E.Challenger_Timer + 1;
               if E.Challenger_Timer >= 25 then
                  E.Challenger_Timer := 0;
                  Match.Step_Challenger_AI (M, E.RNG, E.PvP.Active_Bluff_Emote);
               end if;
            end if;
            if E.Run_Kind = 6 and then E.Pass_Play_Turn = 2
              and then M.Phase = Phase_Lineup_And_Change and then not M.Rule_Draft_Pending
            then
               E.Pass_Play_Turn := 3;
            end if;
         elsif E.Scene = Scene_Tabletop then
            Step_Player_Hand (E);
            if Slot /= M.Hover_Slot then
               if M.Phase = Phase_Glass_Pick and then Slot <= M.Tray_Count
                 and then M.Tray_Drinks (Slot) /= Drink_None
                 and then (M.Tray_Consumed_Mask and Shift_Left (U8'(1), Slot - 1)) = 0
               then
                  Sound (E, Sfx_Focus_Glass);
               else
                  Sound (E, 1);
               end if;
            end if;
            M.Hover_Slot := Slot;
            if (Pressed and Odds_Hud) /= 0 then E.Ui_Flags := E.Ui_Flags xor 1; end if;
            if not E.Reverse_Boss_Active and then E.Run_Kind /= 6 then
               PvP.Tick_PvP_Clock (E.PvP, M, E.RNG, 16);
            end if;
            case M.Phase is
               when Phase_Lineup_And_Change =>
                  if (Pressed and View_Hand) /= 0 then
                     declare
                        Swap_Slot : constant Positive :=
                          (if M.Locked_Permanent_Rule then 2 elsif M.Active_Rules (1) /= Rule_None then 1 else 2);
                     begin
                        Match.Buy_Rule_Swap (M, Swap_Slot, E.RNG, Done);
                        if Done then
                           Sound (E, 64);
                           E.Last_Rules := M.Active_Rules;
                           Trigger_Rule_Cutin (E);
                        end if;
                     end;
                  end if;
                  if (Pressed and Change) /= 0 then
                     Match.Change_Lineup (M, E.RNG, Done);
                     if Done then Sound (E, 16); end if;
                  end if;
                  if (Pressed and Confirm) /= 0 then
                     Match.Confirm_Shuffle (M, E.RNG);
                     if M.Phase /= Phase_Lineup_And_Change then
                        E.Ui_Cursor := 0;
                        Sound (E, Sfx_Put_Glass);
                     end if;
                  end if;
               when Phase_Prep_Cards =>
                  if M.Hand_Count > 1 and then Dir_Y /= 0 then
                     Cycle (E, Dir_Y, M.Hand_Count);
                     Sound (E, 1);
                  end if;
                  declare
                     Selected : constant Hand_Slot := Integer (E.Ui_Cursor) + 1;
                  begin
                     for I in Hand_Slot loop
                        if (Pressed and Shift_Left (U32'(1), I + 7)) /= 0
                          or else (I = Selected and then (Pressed and Interact) /= 0)
                        then
                           Match.Play_Card (M, E.RNG, I, Slot, Done);
                           if Done then Sound (E, 8); end if;
                        end if;
                     end loop;
                  end;
                  E.Ui_Cursor := U8'Min (E.Ui_Cursor, U8 (Integer'Max (0, M.Hand_Count - 1)));
                  if (Pressed and Confirm) /= 0 then Match.Enter_Glass_Pick (M); end if;
               when Phase_Glass_Pick =>
                  if (Pressed and Confirm) /= 0 then
                     declare
                        Before : constant U8 := M.Tray_Consumed_Mask;
                        Alcohol : constant Integer := M.Player_Intox;
                        Rim : constant Boolean := M.Rim_Glow_Warn;
                     begin
                        Match.Pick_Player_Glass (M, E.RNG, Slot);
                        if Before /= M.Tray_Consumed_Mask then
                           Sound (E, 16 or Sfx_Player_Glass);
                           if E.Has_Player_Drink then
                              E.Player_Previous_Alcohol := Alcohol;
                              E.Player_Previous_Rim := Rim;
                              E.Player_Toast_Start := Player_Drink_Duration (E);
                              E.Player_Hand_Left := E.Player_Toast_Start;
                              if E.Has_Player_Toast and then Is_Cheers_Clip (M.Active_Clip_Id)
                                and then E.PvP.Connected_Mask = 0
                              then
                                 E.Player_Toast_Start := E.Player_Toast_Start + Player_Toast_Duration (E);
                                 E.Player_Hand_Left := E.Player_Toast_Start +
                                   (if E.Hand_Timing.FPS = 0 then Hold_Ticks else E.Hand_Timing.Hold_Ticks);
                                 if E.Hand_Timing.FPS /= 0 then
                                    E.Prev_Match_Clip := 0;
                                    E.Video_Timer_Ms := 0;
                                 end if;
                              elsif E.Hand_Timing.Sound_Ticks = 0 then
                                 Sound (E, Sfx_Drink);
                              end if;
                           else
                              Sound (E, Sfx_Drink);
                           end if;
                        end if;
                     end;
                  end if;
               when Phase_Resolution_And_Rules =>
                  declare
                     Before : constant U8 := M.Tray_Consumed_Mask;
                  begin
                     Match.Step_Femme_Turn (M, E.RNG, E.Hand_Timing.Strong_Min);
                     if not E.Has_Round_Results and then Before /= M.Tray_Consumed_Mask then
                        Sound (E, Sfx_Drink);
                     end if;
                  end;
               when Phase_Match_Over =>
                  if E.First_Win_Active then
                     Advance_First_Win (E, (Pressed and Confirm) /= 0);
                  elsif (Pressed and Confirm) /= 0 then
                     if E.Victory.Cues.Reaction.Clip_Id = 0 or else
                       (E.Victory.Started and then E.Victory.Ticks_Left = 0)
                     then
                        Finish (E);
                     elsif not E.Victory.Started then
                        E.Victory.Started := True;
                        E.Victory.Ticks_Left :=
                          (E.Victory.Cues.Reaction.End_PTS - E.Victory.Cues.Reaction.Start_PTS) / 16_667 + 1;
                     end if;
                  end if;
               when Phase_Shuffle_And_Chemistry => null;
            end case;
            if E.Run_Kind = 6 and then E.Pass_Play_Turn = 0 and then M.Phase = Phase_Resolution_And_Rules then
               E.Pass_Play_Turn := 1;
            end if;
            if M.Phase = Phase_Glass_Pick
              and then (M.Hover_Slot /= Natural (E.Prev_Hover_Slot) or else M.Phase /= E.Prev_Match_Phase)
            then
               Match.Update_AI_Tell (M, E.RNG);
            end if;
            E.Prev_Hover_Slot := U8 (M.Hover_Slot);
            E.Prev_Match_Phase := M.Phase;
            if E.Save.Speed_Clock_Sec > 0 and then E.Pause_Page = Menu_Closed
              and then E.Run_Kind in 0 | 3 | 4 and then M.Outcome = Match.Outcome_Ongoing
              and then M.Phase in Phase_Lineup_And_Change | Phase_Prep_Cards | Phase_Glass_Pick
            then
               if M.Phase /= Old_Phase then
                  E.Turn_Clock_Ms := Natural (E.Save.Speed_Clock_Sec) * 1000;
                  E.Turn_Clock_Sub := 0;
               else
                  declare
                     Step_Ms : constant Natural := (if E.Turn_Clock_Sub = 0 then 16 else 17);
                  begin
                     E.Turn_Clock_Sub := (E.Turn_Clock_Sub + 1) mod 3;
                     if E.Turn_Clock_Ms > Step_Ms then
                        E.Turn_Clock_Ms := E.Turn_Clock_Ms - Step_Ms;
                     else
                        E.Turn_Clock_Ms := Natural (E.Save.Speed_Clock_Sec) * 1000;
                        E.Turn_Clock_Sub := 0;
                        case M.Phase is
                           when Phase_Lineup_And_Change => Match.Confirm_Shuffle (M, E.RNG);
                           when Phase_Prep_Cards => Match.Enter_Glass_Pick (M);
                           when Phase_Glass_Pick => Match.Pick_Player_Glass (M, E.RNG, Slot);
                           when others => null;
                        end case;
                     end if;
                  end;
               end if;
            end if;
            if E.Run_Kind = 1 and then E.Puzzle_Status = 0
              and then (M.Outcome /= Match.Outcome_Ongoing
                        or else M.Turn_Number > Puzzles.Puzzle_Turn_Limit (Integer (E.Puzzle_Idx)))
            then
               if M.Outcome in Match.Outcome_Player_Win | Match.Outcome_Player_Overkill_Win then
                  E.Puzzle_Status := 1;
                  E.Save.Puzzle_Solved_Mask := E.Save.Puzzle_Solved_Mask
                    or Shift_Left (U32'(1), Natural (E.Puzzle_Idx - 1));
                  Challenges.Evaluate_Trophies (E.Save);
                  Bump_Save_Revision (E);
               else
                  E.Puzzle_Status := 2;
               end if;
            end if;
         else
            Explore (E, Input, Pressed, Dir_X, Dir_Y, Float (Bar_Walk_DT));
         end if;
         declare
            Rule_Rolled : constant Boolean := M.Rule_Roll_Serial /= E.Last_Rule_Roll_Serial;
         begin
            if E.Scene = Scene_Tabletop and then (Rule_Rolled or else M.Active_Rules /= Old_Rules) then
               E.Last_Rule_Roll_Serial := M.Rule_Roll_Serial;
               if not Rule_Rolled
                 and then (M.Active_Rules = [Rule_None, Rule_None]
                           or else (M.Active_Rules (1) = Old_Rules (1)
                                    and then M.Active_Rules (2) = Rule_None
                                    and then Old_Rules (2) /= Rule_None))
               then
                  E.Last_Rules := M.Active_Rules;
               elsif Rule_Rolled or else M.Active_Rules /= E.Last_Rules then
                  E.Last_Rules := M.Active_Rules;
                  Sound (E, 64);
                  if E.Has_Ui_Extras and then E.PvP.Connected_Mask = 0 and then E.Run_Kind /= 1 then
                     E.Rule_Modal_Pending := True;
                  else
                     Trigger_Rule_Cutin (E);
                  end if;
               end if;
            end if;
         end;
         if M.Outcome /= Old_Outcome and then M.Outcome /= Match.Outcome_Ongoing then
            declare
               Won : constant Boolean := M.Outcome in Match.Outcome_Player_Win | Match.Outcome_Player_Overkill_Win;
            begin
               E.First_Win_Active := Won and then E.PvP.Connected_Mask = 0
                 and then M.Config.Story_Stage = 1 and then E.Save.Win_Count = 0 and then E.First_Win.Total > 0;
               if M.Outcome = Match.Outcome_Self_Pollution then
                  E.Cutin_Pulse_Seq := (E.Cutin_Pulse_Seq + 1) and 15;
                  E.Cutin_Sfx_Pulse := Shift_Left (E.Cutin_Pulse_Seq, 4) or 6;
               elsif M.Outcome = Match.Outcome_Draw
                 or else (M.Outcome = Match.Outcome_Player_Overkill_Win
                          and then E.PvP.Connected_Mask = 0 and then not E.First_Win_Active)
               then
                  declare
                     High_Tier : constant Boolean := Match_Stage (M) = 4
                       or else (Match_Stage (M) = 5 and then Is_Tenth_Round (M));
                     Specials : constant Pak.Fam_Special_Clips := Pak.Read_Fam_Specials (E.Pak);
                     Ref : Pak.Fam_Clip_Ref :=
                       (if High_Tier then Specials.Overkill_High else Specials.Overkill_Low);
                  begin
                     if Ref.Clip = 0 then
                        Ref := (Reel => U8 (Pak.Extras_Reel), Clip => (if High_Tier then 511 else 510));
                     end if;
                     if not Cue_Exists (E, Ref) then Ref := (0, 10); end if;
                     One_Shot_Exact (E, Ref.Reel, Ref.Clip);
                     -- The one-shot starts after any active Femme drink reaction.
                     E.Overkill_Pending_Ms := E.Video_Timer_Ms;
                  end;
               end if;
               if not E.First_Win_Active and then M.Outcome = Match.Outcome_Player_Win
                 and then E.PvP.Connected_Mask = 0
               then
                  E.Victory.Cues := Pak.Read_Victory
                    (E.Pak, U32 (Match_Stage (M)), U32 (M.Femme_Intox), Is_Tenth_Round (M));
               end if;
               if not (E.First_Win_Active and then E.First_Win.Sting) then
                  Sound (E, (if Won then 128 else 256));
               end if;
            end;
         end if;
         if E.First_Win_Outro and then E.Scene = Scene_Bar3D and then E.Pause_Page = Menu_Closed
           and then not Was_Paused and then not E.Bar_Dialogue_Open
         then
            if E.First_Win_Row = 0 then
               if E.First_Win_Delay > 0 then
                  E.First_Win_Delay := E.First_Win_Delay - 1;
               elsif E.First_Win_Fade_Left > 0 then
                  E.First_Win_Fade_Left := E.First_Win_Fade_Left - 1;
               else
                  Enter_First_Win_Page (E, E.First_Win.Total);
               end if;
            elsif E.First_Win_Delay > 0 then
               E.First_Win_Delay := E.First_Win_Delay - 1;
            else
               E.First_Win_Outro := False;
               E.First_Win_Row := 0;
               E.First_Win_Page := (others => <>);
            end if;
         end if;
         if E.Selected_Ending /= 0 and then E.Selected_Ending /= Old_Ending then
            Start_Ending_Scene (E, E.Selected_Ending);
            Sound (E, 512);
         end if;
         declare
            Waiting : constant Boolean := E.Scene = Scene_Tabletop and then Pending_Player_Alcohol (E);
            Alcohol : constant Integer := (if Waiting then E.Player_Previous_Alcohol else M.Player_Intox);
            Rim : constant Boolean := (if Waiting then E.Player_Previous_Rim else M.Rim_Glow_Warn);
         begin
            Ratio := Float'Min (1.0, Float (Alcohol) / Float (Integer'Max (1, M.Player_Max)));
            Render := (Scene_Mode => Scene_Mode'Enum_Rep (E.Scene),
                    Prologue_Light => (if E.Scene not in Scene_Prologue | Scene_Prologue_Walk then 0
                                       elsif E.Prologue_Row <= E.Prologue.First_End then 1 else 2),
                    Player_Intox => Integer_16 (Alcohol), Player_Max_Intox => Integer_16 (M.Player_Max),
                    Femme_Intox => Integer_16 (M.Femme_Intox), Femme_Max_Intox => Integer_16 (M.Femme_Max),
                    Coins => Unsigned_16 (M.Coins), Candles => U8 (B.Active_Candles),
                    Tray_Count => U8 (M.Tray_Count), Rim_Glow_Warn => Flag (Rim),
                    Prologue_Walk_Hint => Flag (E.Scene = Scene_Prologue_Walk and then E.Prologue_Walk_Hint),
                    Drunk_Shader_Pct => (if E.Scene = Scene_Painting then 0.0 else C_Float (Ratio)),
                    Audio_Muffle_Pct => (if E.Scene = Scene_Tabletop
                      or else (E.Scene = Scene_Flowchart and then E.Previous = Scene_Tabletop)
                      then C_Float (Ratio) else 0.0),
                    Cam_Pos => [C_Float (B.Pos_X), C_Float (B.Pos_Y), C_Float (B.Pos_Z)],
                    Cam_Yaw_Rad => C_Float (B.Yaw_Rad),
                    Cam_Pitch_Rad => (if E.Soul_Playback = Soul_Key_Reveal
                       then -1.04719755 else C_Float (B.Pitch_Rad)),
                    Prologue_Sounds => (if E.Scene = Scene_Prologue then E.Prologue_Sounds else 0),
                    Scene_Blackout => (case E.Scene is
                                         when Scene_Prologue => E.Prologue_Blackout,
                                         when Scene_Bar3D =>
                                            (case E.Soul_Playback is
                                                when Soul_Key_Gap => U8 (U32'Min (21, E.Soul_Tick) * 255 / 21),
                                                when Soul_Key_Reveal => 255 - U8 (U32'Min (30,
                                                  U32'Max (72, E.Soul_Tick) - 72) * 255 / 30),
                                                when others => (if E.Key_Talk_Transition /= Talk_Steady then Key_Talk_Blackout (E)
                                                                else First_Win_Blackout (E))),
                                         when others => 0),
                    Prologue_Wave_Frame =>
                      (if E.Prologue_Wave_Left > 0 and then E.Prologue_Row <= E.Prologue.First_End
                         and then E.Scene in Scene_Prologue | Scene_Prologue_Walk
                       then 1 + U8 ((E.Prologue_Walk.Wave_Ticks - E.Prologue_Wave_Left) *
                                    U32 (E.Prologue_Walk.Wave_Frames) / E.Prologue_Walk.Wave_Ticks)
                       else 0),
                    Active_Video => (0, 0, 0, 0, 0, 16));
         end;
         E.Prologue_Sounds := 0;
         if E.Prologue_Wave_Left > 0 and then E.Pause_Page /= Menu_Prologue_Skip then
            E.Prologue_Wave_Left := E.Prologue_Wave_Left - 1;
         end if;
         if E.Pause_Page = Menu_Closed then
            if E.Vfx_Kind /= 0 then
               if E.Vfx_Tick + 1 >= E.Vfx_Duration then
                  E.Vfx_Kind := 0; E.Vfx_Tick := 0;
               else
                  E.Vfx_Tick := E.Vfx_Tick + 1;
               end if;
            end if;
            if E.Cutin_Kind /= 0 then
               if E.Cutin_Tick + 1 >= E.Cutin_Duration then
                  E.Cutin_Kind := 0; E.Cutin_Tick := 0;
               else
                  E.Cutin_Tick := E.Cutin_Tick + 1;
               end if;
            end if;
         end if;
         if E.Pause_Page = Menu_Closed and then E.Cutin_Kind = 0 and then E.Rule_Modal_Pending
           and then E.PvP.Connected_Mask = 0 and then E.Scene = Scene_Tabletop
           and then M.Phase = Phase_Lineup_And_Change
         then
            E.Rule_Modal_Pending := False;
            E.Pause_Page := Menu_Rule_Suggest;
            E.Pause_Cursor := 1;
         end if;
         if E.Scene = Scene_Tabletop and then E.Pause_Page = Menu_Closed then
            for I in 1 .. M.Hand_Count loop
               if M.Hand (I).Active then Save.Reveal_Trick (E.Save, M.Hand (I).Card, M.Hand (I).Tier); end if;
            end loop;
         end if;
         Select_Video (E, Turbo, Was_Paused and then E.Pause_Page = Menu_Closed, Reel, Clip);
         if E.Pak_Mounted and then (Clip /= 0 or else E.Selected_Ending = 0) then
            Pak.Lookup_Cue (E.Pak, U32 (Reel), Clip, Found, Cue);
            if not Found and then E.Scene not in Scene_Prologue | Scene_Prologue_Walk then
               Pak.Lookup_Cue (E.Pak, 0, 1, Found, Cue);
            end if;
            if Found then
               Render.Active_Video := (Cue.Reel_Id, Cue.Start_PTS, Cue.End_PTS, Cue.Outcome_PTS,
                                       Flag ((Cue.Flags and 1) /= 0 and then
                                         not (Reel = 0 and then Clip = 14 and then E.Scene = Scene_Tabletop
                                              and then E.Pause_Page /= Menu_Rule_Suggest
                                              and then E.PvP.Active_Bluff_Emote = Bluff_Flustered)),
                                       (if E.Pause_Page = Menu_Closed and then Input.Turbo_Hold /= 0
                                         and then Cue.Reel_Id not in Pak.Victory_Reel | Pak.Soul_Reel then 40 else 16));
            end if;
         end if;
         return OK;
      end;
   end Tick_Frame;

   function Query_Player_Hand (Texture_Ptr : System.Address) return Unsigned_8 is
      Texture : U8 with Import, Address => Texture_Ptr;
   begin
      if not Ready then return Not_Ready; end if;
      if Texture_Ptr = System.Null_Address then return Invalid_Argument; end if;
      declare
         E renames Pointers.To_Pointer (Engine_Addr).all;
         Left : constant U32 := E.Player_Hand_Left;
         Drink : constant U32 := Player_Drink_Duration (E);
         FPS : constant U32 := E.Hand_Timing.FPS;
      begin
         if E.Soul_Playback in Soul_Ready | Soul_Drinking then
            declare
               Frame : constant U32 := (if E.Soul_Playback = Soul_Ready then 0 else E.Soul_Tick * FPS / 60);
            begin
               Texture := (if Frame < E.Soul_Media.Frames then
                             Drink_First_Texture + E.Hand_Timing.Drink (Natural (Frame)) else 0);
            end;
         elsif E.Scene /= Scene_Tabletop or else Left = 0 then
            Texture := 0;
         elsif Player_Holding_Glass (E) then
            Texture := Hold_Texture;
         elsif Left <= Drink then
            declare
               Elapsed : constant U32 := Drink - Left;
            begin
               Texture := Drink_First_Texture +
                 (if FPS = 0 then U8 (Elapsed * 2 / 5)
                  else E.Hand_Timing.Drink (Natural (Elapsed * FPS / 60)));
            end;
         else
            declare
               Elapsed : constant U32 := E.Player_Toast_Start - Left;
            begin
               Texture := Toast_First_Texture +
                 (if FPS = 0 then U8'Min (Toast_Frames - 1, U8 (Elapsed * 2 / 5))
                  else E.Hand_Timing.Toast (Natural (Elapsed * FPS / 60)));
            end;
         end if;
         return OK;
      end;
   end Query_Player_Hand;

   function Query_Menu (Menu_Ptr : System.Address) return Unsigned_8 is
      Menu : Game_Menu_State with Import, Address => Menu_Ptr;
   begin
      if not Ready then return Not_Ready; end if;
      if Menu_Ptr = System.Null_Address then return Invalid_Argument; end if;
      declare
         E renames Pointers.To_Pointer (Engine_Addr).all;
      begin
         Menu := (Menu_Page'Pos (E.Pause_Page), E.Pause_Cursor, E.Camera_Speed,
                  E.Walking_Speed, Flag (E.Invert_Camera_Y), E.Render_Resolution);
         return OK;
      end;
   end Query_Menu;

   function Query_Ui_Extra (Extra_Ptr : System.Address) return Unsigned_8 is
      Extra : Ui_Extra_State with Import, Address => Extra_Ptr;
      Raw : Bytes (1 .. Ui_Extra_State'Size / 8) with Import, Address => Extra_Ptr;
   begin
      if not Ready then return Not_Ready; end if;
      if Extra_Ptr = System.Null_Address then return Invalid_Argument; end if;
      declare
         E renames Pointers.To_Pointer (Engine_Addr).all;
         S renames E.Save;
         M renames E.Match;
         Base, Specials, Mult, Bonus : Natural;
      begin
         Raw := [others => 0];
         Extra.Active_Vfx_Kind := E.Vfx_Kind;
         Extra.Active_Vfx_Slot := E.Vfx_Slot;
         Extra.Active_Vfx_Frame := E.Vfx_Tick;
         if E.Cutin_Kind /= 0 then
            Extra.Active_Cutin_Kind :=
              (E.Cutin_Kind and 15) or
              Shift_Left
                (U8 (Natural'Min
                   (15, Natural (E.Cutin_Tick) * 6 / Natural'Max (1, Natural (E.Cutin_Duration)))),
                 4);
         else
            Extra.Active_Cutin_Kind := 0;
         end if;
         Extra.Cutin_Sfx_Pulse := E.Cutin_Sfx_Pulse;
         Extra.Difficulty := Flag (S.Active.Difficulty = Diff_Strong);
         Extra.Turn_Number := U8 (Natural'Min (255, M.Turn_Number));
         Extra.Starting_Cards := (if S.Player_Level >= 15 then 2 elsif S.Player_Level >= 6 then 1 else 0);
         Extra.Prev_Player_Level := E.Prev_Player_Level;
         Extra.Prev_Max_Intox := E.Prev_Max_Intox;
         Extra.Prev_Hand_Limit := E.Prev_Hand_Limit;
         Extra.Prev_Candles := E.Prev_Candles;
         Extra.Language_Index := E.Language_Index;

         Match.Challenge_Bonus_Stats (M, Base, Specials, Mult, Bonus);
         Extra.Challenge_Base := U8 (Natural'Min (255, Base));
         Extra.Challenge_Specials := U8 (Natural'Min (255, Specials));
         Extra.Challenge_Mult_X10 := U8 (Mult);
         Extra.Challenge_Bonus := Unsigned_16 (Natural'Min (65535, Bonus));

         Extra.Ghost_Icons_Mask := Unsigned_16 (S.Active.Key_Flags and 3);
         if Save.Known_Trick_Rank (S, Card_Check) > 1 or else Save.Known_Trick_Rank (S, Card_Cool_Off) > 1
           or else Save.Known_Trick_Rank (S, Card_Double_Fist) > 1 or else S.Earned_Lost_Tier > 0
         then
            Extra.Ghost_Icons_Mask := Extra.Ghost_Icons_Mask or 2 ** 2;
         end if;
         for D in 0 .. 6 loop
            if (Shift_Right (S.Earned_Souls_Bitset, D * 5) and 31) /= 0 then
               Extra.Ghost_Icons_Mask := Extra.Ghost_Icons_Mask or Shift_Left (Unsigned_16'(1), D + 3);
            end if;
         end loop;
         if S.Earned_Candles > 0 or else S.Earned_Virtue_Count > 0 then
            Extra.Ghost_Icons_Mask := Extra.Ghost_Icons_Mask or 2 ** 10;
         end if;
         if S.Goddess_Fragment_Ever_Seen or else S.Earned_Cursed_Count > 0 then
            Extra.Ghost_Icons_Mask := Extra.Ghost_Icons_Mask or 2 ** 11;
         end if;
         Extra.Tips_Unlocked_Mask := Tips_Unlocked_Mask (E);
         return OK;
      end;
   end Query_Ui_Extra;

   function Set_Render_Resolution (Resolution : U8) return U8 is
   begin
      if not Ready then return Not_Ready; end if;
      if Resolution not in Resolution_Setting then return Invalid_Argument; end if;
      Pointers.To_Pointer (Engine_Addr).all.Render_Resolution := Resolution;
      return OK;
   end Set_Render_Resolution;

   function Query_Bar_Soul (Out_Ptr : System.Address) return Unsigned_8 is
      Output : Bar_Soul_UI with Import, Address => Out_Ptr;
      Raw : Bytes (1 .. Bar_Soul_UI'Size / 8) with Import, Address => Out_Ptr;
   begin
      if not Ready then return Not_Ready; end if;
      if Out_Ptr = System.Null_Address then return Invalid_Argument; end if;
      declare
         E renames Pointers.To_Pointer (Engine_Addr).all;
         S renames E.Save;
         B renames E.Bar3D;
         Cursed_Ready : constant Boolean := Cursed_Mirror_Ready (E);
         Used : constant U8 := S.Search_Used_And_Cap and 15;
         Capacity : constant U8 := Shift_Right (S.Search_Used_And_Cap, 4);
      begin
         Raw := [others => 0];
         Output.Active_Kind := E.Extra_Soul_Kind;
         Output.Soul_Id := E.Extra_Soul_Id;
         if B.Stat_Soul_Available then Output.Stat_Spot_Mask := Output.Stat_Spot_Mask or 1; end if;
         if B.Buff_Soul_Available then Output.Stat_Spot_Mask := Output.Stat_Spot_Mask or 2; end if;
         if B.Relic_Shop_Available then Output.Stat_Spot_Mask := Output.Stat_Spot_Mask or 4; end if;
         if Cursed_Ready then Output.Stat_Spot_Mask := Output.Stat_Spot_Mask or 8; end if;
         if B.Active_Prompt = Bar3D.Zone_Id'Pos (Bar3D.Zone_Stat_Soul) + 1 then
            Output.Focused_Extra_Spot := 1;
         elsif B.Active_Prompt = Bar3D.Zone_Id'Pos (Bar3D.Zone_Buff_Soul) + 1 then
            Output.Focused_Extra_Spot := 2;
         elsif B.Active_Prompt = Bar3D.Zone_Id'Pos (Bar3D.Zone_Relic_Shop) + 1 then
            Output.Focused_Extra_Spot := 3;
         elsif B.Active_Prompt = Bar3D.Zone_Id'Pos (Bar3D.Zone_Restroom_Mirror) + 1 and then Cursed_Ready then
            Output.Focused_Extra_Spot := 4;
         end if;
         Output.Stat_Soul_Id := S.Stat_Soul_Offer_Id;
         Output.Buff_Soul_Id := S.Buff_Soul_Offer_Id;
         if Cursed_Ready then Output.Cursed_Soul_Tier := U8 (B.Earned_Cursed_Count + 1); end if;
         Output.Next_Round_Buff_Mask := S.Next_Round_Soul_Flags;
         Output.Active_Price := E.Extra_Soul_Price;
         Output.Search_Remaining := (if Used < Capacity then Capacity - Used else 0);
         Output.Search_Capacity := Capacity;
         Output.Virtue_Max_Bonus := U8 (B.Active_Virtue_Count * 5);
         Output.Cursed_Max_Bonus := U8 (Bar3D.Cursed_Max_Bonus (B.Active_Cursed_Count));
         return OK;
      end;
   end Query_Bar_Soul;

   function Query_V2 (Out_Ptr : System.Address) return Unsigned_8 is
      Output : V2_State with Import, Address => Out_Ptr;
      Raw : Bytes (1 .. V2_State'Size / 8) with Import, Address => Out_Ptr;
   begin
      if not Ready then return Not_Ready; end if;
      if Out_Ptr = System.Null_Address then return Invalid_Argument; end if;
      declare
         E renames Pointers.To_Pointer (Engine_Addr).all;
         S renames E.Save;
         M renames E.Match;
         P renames E.PvP;
      begin
         Raw := [others => 0];
         Output.Run_Kind := E.Run_Kind;
         Output.Ascension_Level := (if E.Run_Kind = 2 then 0 else S.Active_Ascension);
         Output.Ascension_Unlocked := S.Ascension_Unlocked;
         Output.AI_Personality := (if E.Run_Kind = 2 then E.Daily_AI else S.Ai_Personality);
         Output.AI_Tell_Emote := Bluff_Emote'Enum_Rep (M.AI_Tell_Emote);
         Output.Speed_Clock_Sec := (if E.Run_Kind not in 0 | 3 | 4 then 0 else S.Speed_Clock_Sec);
         Output.Turn_Clock_MS := U16 (Natural'Min (65535, E.Turn_Clock_Ms));
         Output.Mutator_Mask := (if E.Run_Kind = 2 then E.Daily_Mutators else S.Mutator_Mask);
         Output.Active_Rule2_Id := Rule_Id'Enum_Rep (M.Active_Rules (2));
         Output.Visual_Shader_Mode := S.Visual_Shader_Mode;
         Output.Unlocked_Shader_Mask := Challenges.Unlocked_Shader_Mask (S.Trophies_Mask);
         Output.Puzzle_Index := E.Puzzle_Idx;
         Output.Puzzle_Total := U8 (Puzzles.Puzzle_Count);
         Output.Puzzle_Status := E.Puzzle_Status;
         Output.Puzzle_Hint_Open := Flag (E.Puzzle_Hint_Open);
         Output.Reverse_Boss_Active := Flag (E.Reverse_Boss_Active);
         Output.Puzzle_Solved_Mask := S.Puzzle_Solved_Mask;
         Output.Pass_Play_Turn := E.Pass_Play_Turn;
         Output.Crowd_Vote_Active := Flag (P.Crowd_Vote_Active);
         Output.Crowd_Vote_Counts := [P.Crowd_Votes (1), P.Crowd_Votes (2), P.Crowd_Votes (3)];
         Output.Shop_Relics := E.Shop_Relics;
         Output.Shop_Prices := E.Shop_Prices;
         Output.Equipped_Relics := [S.Active.Relics (0), S.Active.Relics (1), S.Active.Relics (2)];
         Output.Restroom_Pitstop_Open := Flag (E.Restroom_Pitstop_Open);
         Output.Run_Grade := E.Run_Grade;
         Output.Run_Score := E.Run_Score;
         Output.Endless_Best_Round := S.Endless_Best_Round;
         Output.Daily_Ymd := E.Daily_Ymd;
         Output.Daily_Best_Score := (if S.Daily_Last_Ymd = E.Daily_Ymd then S.Daily_Best_Score else 0);
         Output.Trophies_Mask := S.Trophies_Mask;
         for I in E.Receipt_Code'Range loop
            Output.Receipt_Code (I - 1) := Interfaces.C.To_C (E.Receipt_Code (I));
         end loop;
         Output.Receipt_Code (11) := Interfaces.C.nul;
         for I in S.Hall_Of_Fame'Range loop
            Output.Hof_Scores (I) := S.Hall_Of_Fame (I).Score;
            Output.Hof_Meta (I) := S.Hall_Of_Fame (I).Meta;
            Output.Hof_Rounds (I) := S.Hall_Of_Fame (I).Rounds;
         end loop;
         return OK;
      end;
   end Query_V2;

   function V2_Action (Cmd, Arg0, Arg1 : Unsigned_8; Arg2 : Unsigned_32) return Unsigned_8 is
      pragma Unreferenced (Arg1);  -- Reserved by the C ABI.
   begin
      if not Ready then return Not_Ready; end if;
      if Cmd not in 1 .. V2_Command'Pos (V2_Command'Last) + 1 then return Invalid_Argument; end if;
      return Apply_V2_Action (Pointers.To_Pointer (Engine_Addr).all, V2_Command'Val (Cmd - 1), Arg0, Arg2);
   end V2_Action;

   function Query_Host_Settings (Out_Ptr : System.Address) return Unsigned_8 is
      S : Host_Settings with Import, Address => Out_Ptr;
   begin
      if not Ready then return Not_Ready; end if;
      if Out_Ptr = System.Null_Address then return Invalid_Argument; end if;
      declare
         E renames Pointers.To_Pointer (Engine_Addr).all;
      begin
         S := (Master_Volume => E.Master_Volume, Bgm_Volume => E.Bgm_Volume,
               Sfx_Volume => E.Sfx_Volume, Voice_Volume => E.Voice_Volume,
               Fullscreen => Flag (E.Fullscreen_Enabled), Bloom_Enabled => Flag (E.Bloom_Enabled),
               Rumble_Enabled => Flag (E.Rumble_Enabled), Show_Fps => Flag (E.Show_Fps),
               Language_Index => E.Language_Index, Visual_Shader_Mode => E.Save.Visual_Shader_Mode,
               Room_Reverb => Flag (E.Room_Reverb), Pad2 => 0);
      end;
      return OK;
   end Query_Host_Settings;

   function Set_Host_Settings (In_Ptr : System.Address) return Unsigned_8 is
      S : constant Host_Settings with Import, Address => In_Ptr;
   begin
      if not Ready then return Not_Ready; end if;
      if In_Ptr = System.Null_Address then return Invalid_Argument; end if;
      declare
         E renames Pointers.To_Pointer (Engine_Addr).all;
      begin
         E.Master_Volume := U8'Min (S.Master_Volume, 100);
         E.Bgm_Volume := U8'Min (S.Bgm_Volume, 100);
         E.Sfx_Volume := U8'Min (S.Sfx_Volume, 100);
         E.Voice_Volume := U8'Min (S.Voice_Volume, 100);
         E.Fullscreen_Enabled := S.Fullscreen /= 0;
         E.Bloom_Enabled := S.Bloom_Enabled /= 0;
         E.Rumble_Enabled := S.Rumble_Enabled /= 0;
         E.Show_Fps := S.Show_Fps /= 0;
         E.Room_Reverb := S.Room_Reverb /= 0;
         if S.Language_Index <= 15 then E.Language_Index := S.Language_Index; end if;
         if S.Visual_Shader_Mode = 0
           or else (S.Visual_Shader_Mode <= 4
                    and then (Challenges.Unlocked_Shader_Mask (E.Save.Trophies_Mask)
                              and Shift_Left (U8'(1), Natural (S.Visual_Shader_Mode))) /= 0)
         then
            Set_Shader_Mode (E, S.Visual_Shader_Mode);
         end if;
      end;
      return OK;
   end Set_Host_Settings;

   package Ending_Scene_Pointers is new System.Address_To_Access_Conversions (Ending_Scene_State);

   function Query_Ending_Scene (Scene_Ptr : System.Address) return Unsigned_8 is
   begin
      if not Ready then return Not_Ready; end if;
      if Scene_Ptr = System.Null_Address then return Invalid_Argument; end if;
      declare
         E renames Pointers.To_Pointer (Engine_Addr).all;
         S renames Ending_Scene_Pointers.To_Pointer (Scene_Ptr).all;
         Raw : Bytes (1 .. Ending_Scene_State'Size / 8) with Import, Address => S'Address;
      begin
         Raw := [others => 0];
         S.Active := Flag (E.Endings.Count = 11 and then E.Selected_Ending in 1 .. 11);
         S.Trick_Sfx_Card := E.Trick_Sfx_Pulse;
         if S.Active /= 0 then
            declare
               H renames E.Endings.Headers (Natural (E.Selected_Ending));
               P renames E.Ending_Page;
            begin
               S.Ending_Id := E.Selected_Ending;
               S.UE_Ending_Idx := H.UE_Index;
               S.Heading_Kind := H.Heading_Kind;
               S.Flags := P.Flags;
               S.Fade_Alpha := E.Ending_Fade;
               S.Caption_Y_Pct := P.Caption_Y_Pct;
               S.Sfx_Id := E.Ending_Sfx_Pulse;
               S.Panel_Id := P.Panel_Id;
               S.Line_Id := P.Line_Id;
               S.Voice_Id := P.Voice_Id;
               S.Title_Line_Id := H.Title_Line;
               S.Heading_Line_Id := H.Heading_Line;
               S.Call_Line_Id := H.Call_Line;
               S.Call_Voice_Id := H.Call_Voice;
               S.Page_Index := E.Ending_Page_Idx - H.First_Page;
               S.Page_Count := H.Page_Count;
            end;
         end if;
         return OK;
      end;
   end Query_Ending_Scene;

   function Query_Hud (Hud_Ptr : System.Address; Hud_Bytes : Size_T) return Unsigned_8 is
      H : Hud_State;
      Raw : Bytes (1 .. Hud_State'Size / 8) with Import, Address => H'Address;
      Code : RNG.Seed_Code_Str;
      procedure Put (Address : System.Address; Offset, Count : Natural) is
      begin
         if Hud_Bytes >= Size_T (Offset + Count) then
            Copy (Hud_Ptr + Storage_Offset (Offset), Address, Count);
         end if;
      end Put;
   begin
      if not Ready then return Not_Ready; end if;
      if Hud_Ptr = System.Null_Address then return Invalid_Argument; end if;
      declare
         E renames Pointers.To_Pointer (Engine_Addr).all;
         M renames E.Match;
         S renames E.Save;
         B renames E.Bar3D;
      begin
         Raw := [others => 0];
         H.Ruleset_Mode := Ruleset_Mode'Enum_Rep (S.Mode);
         H.Match_Phase := Match_Phase'Enum_Rep (M.Phase);
         H.Story_Level := U8 (S.Active.Story_Stage);
         H.Round_Index := U8 (S.Active.Round_Index);
         H.Cursor_Slot := E.Cursor;
         H.Tray_Count := U8 (M.Tray_Count);
         H.Hand_Count := U8 (M.Hand_Count);
         H.Active_Rule_Id := Rule_Id'Enum_Rep (M.Active_Rules (1));
         H.Active_Rule_Swap_Cost := Unsigned_16 (Match.Current_Rule_Swap_Cost (M, (if M.Locked_Permanent_Rule then 2 elsif M.Active_Rules (1) /= Rule_None then 1 else 2)));
         for I in Tray_Slot loop
            if M.Phase = Phase_Lineup_And_Change then
               H.Tray_Drink_Ids (I - 1) := Drink_Id'Enum_Rep (M.Lineup_Drinks (I));
               H.Tray_Intox_Delta (I - 1) :=
                 (case M.Lineup_Drinks (I) is
                     when Drink_None => 0,
                     when Drink_Hellmouth | Drink_Lucifabsinthe | Drink_Belphemead |
                          Drink_Asmoretto => 1,
                     when Drink_Hellquila | Drink_Satavodka | Drink_Mammotreau |
                          Drink_Leviavit | Drink_Beelzebourbon => 5,
                     when Drink_Water => -3,
                     when Drink_Hellspirytus => 9,
                     when Drink_Astaquila => Integer_16 (Integer'Min (99, Integer'Max (1, M.Femme_Intox))));
            else
               H.Tray_Drink_Ids (I - 1) := Drink_Id'Enum_Rep (M.Tray_Drinks (I));
               H.Tray_Intox_Delta (I - 1) := Integer_16 (M.Tray_Effective_ABVs (I));
            end if;
            H.Coaster_Fermentation_Turns (I - 1) := U8 (M.Chemistry.Ferment_Stacks (I));
         end loop;
         if M.Phase = Phase_Lineup_And_Change then
            H.Tray_Revealed_Mask := Shift_Left (U8'(1), M.Tray_Count) - 1;
            H.Tray_Consumed_Mask := 0;
         else
            H.Tray_Revealed_Mask := M.Tray_Peeked_Mask;
            H.Tray_Consumed_Mask := M.Tray_Consumed_Mask;
         end if;
         H.Volatile_Adjacency_Mask := M.Chemistry.Volatile_Adjacent_Mask;
         for I in Hand_Slot loop H.Hand_Card_Ids (I - 1) := Card_Id'Enum_Rep (M.Hand (I).Card); end loop;
         H.Prompt_Id := Unsigned_16 (B.Active_Prompt);
         H.Prompt_Enabled := Flag (B.Active_Prompt /= 0);
         H.Mirror_Down_Tuning := Flag (E.Mirror_Open);
         H.Earned_Player_Max_Intox := Integer_16
           (Integer'Min (500, Base_Max (E) + B.Earned_Virtue_Count * 5 +
                         Bar3D.Cursed_Max_Bonus (B.Earned_Cursed_Count)));
         H.Active_Player_Max_Intox := Integer_16 (M.Player_Max);
         H.Earned_Hand_Capacity := U8 (Hand_Limit (E));
         H.Active_Hand_Capacity := U8 (Hand_Limit (E));
         H.Search_After_Loss := Flag (S.Active.Search_After_Loss);
         H.Player_Level := U8 (S.Player_Level);
         H.Victory_Wait := Flag (E.Victory.Ticks_Left > 0 or else
           (E.First_Win_Active and then (E.First_Win_Delay > 0 or else E.First_Win_Page.Automatic)));
         if (E.First_Win_Active and then
             (E.First_Win_Delay = 0 or else E.First_Win_Page.Automatic or else E.First_Win_Closing))
           or else (E.First_Win_Outro and then not E.Bar_Dialogue_Open)
         then
            H.First_Win_Line := E.First_Win_Page.Line;
         end if;
         if E.Player_Levels (Player_Lvl'First).Alcohol_Max > 0 and then S.Player_Level < Player_Lvl'Last then
            declare
               Cost : constant U32 := Level_Cost (E, S.Player_Level + 1);
               Spent : constant U32 := Starting_XP (E);
               Within_Level : constant U32 := U32'Max (S.Total_XP_Drunk, Spent) - Spent;
            begin
               H.Player_XP := Unsigned_16 (U32'Min (Cost, Within_Level));
               H.Next_Level_XP := Unsigned_16 (Cost);
            end;
         end if;
         for Card in E.Save.Trick_Ranks'Range loop
            H.Earned_Card_Levels (Card_Id'Pos (Card) - 1) := U8 (Save.Known_Trick_Rank (E.Save, Card));
         end loop;
         for I in 1 .. M.Hand_Count loop
            if M.Hand (I).Active and then M.Hand (I).Card /= Card_None then
               declare
                  Slot : constant Natural := Card_Id'Pos (M.Hand (I).Card) - 1;
               begin
                  H.Active_Card_Levels (Slot) := U8'Max (H.Active_Card_Levels (Slot), U8 (M.Hand (I).Tier));
               end;
            end if;
         end loop;
         H.Ending_Unlocked_Mask := S.Endings_Unlocked_Mask;
         H.Selected_Ending_Id := E.Selected_Ending;
         H.Snapshot_Occupied_Mask := S.Snapshot_Occupied_Mask;
         H.Pvp_Pin := U32 (E.PvP.PIN);
         H.Pvp_Connected_Mask := E.PvP.Connected_Mask;
         H.Active_Bluff_Emote := Bluff_Emote'Enum_Rep (E.PvP.Active_Bluff_Emote);
         H.Active_Seal_Mask := S.Active.Seal_Mask;
         for I in 1 .. S.Seals_Highest_Cleared loop H.Earned_Seal_Mask := H.Earned_Seal_Mask or Shift_Left (U8'(1), I - 1); end loop;
         for Id of S.Active.Relics loop
            if Id in 1 .. 64 then H.Active_Relic_Mask := H.Active_Relic_Mask or Shift_Left (U64'(1), Natural (Id) - 1); end if;
         end loop;
         RNG.Encode_Seed_Code (E.RNG.Seed32 and 16#0FFF_FFFF#, S.Mode, Code);
         for I in H.Seed_Code'Range loop H.Seed_Code (I) := Interfaces.C.To_C (Code (I + 1)); end loop;
         H.Audio_Stem_Id := E.Audio_Stem_Id;
         H.Earned_Cursed_Count := U8 (B.Earned_Cursed_Count); H.Active_Cursed_Count := U8 (B.Active_Cursed_Count);
         H.Earned_Lost_Tier := U8 (B.Earned_Lost_Tier); H.Active_Lost_Tier := U8 (B.Active_Lost_Tier);
         H.Earned_Candles := U8 (B.Earned_Candles); H.Active_Candles := U8 (B.Active_Candles);
         H.Earned_Virtue_Count := U8 (B.Earned_Virtue_Count); H.Active_Virtue_Count := U8 (B.Active_Virtue_Count);
         H.Location_State := Location_Kind'Enum_Rep (B.Location);
         H.Triptych_Progress := U8 (B.Triptych_Progress); H.Bunny_Spots_Mask := B.Bunny_Spots_Mask;
         H.One_Night_Room_Visits := U8 (B.One_Night_Room_Visits);
         H.One_Drink_Chat_Buff := Flag (B.One_Drink_Chat_Buff); H.Key_Flags := S.Active.Key_Flags;
         H.Match_Outcome := U8 (Match.Match_Outcome'Pos (M.Outcome));
         H.Rule_Gauge := U8 (M.Rule_Gauge);
         H.Free_Changes_Left := U8 (M.Free_Changes_Left);
         H.Ui_Cursor := (case E.Scene is
                            when Scene_Prologue => E.Prologue_Page.Line,
                            when Scene_Painting => E.Painting_Row,
                            when others => (if E.Key_Talk_Transition /= Talk_Steady then 0
                                            elsif E.Bar_Dialogue_Open then E.Bar_Dialogue_Line else E.Ui_Cursor));
         H.Ui_Flags :=
           (if E.Scene in Scene_Bar3D .. Scene_Room3D
            then (E.Ui_Flags and 16#FE#) or (if E.Bar_Map_Open then 1 else 0)
            else E.Ui_Flags)
           or (if E.Selected_Ending /= 0 then 8 else 0)
           or E.Stool_Menu or (if E.Bar_Dialogue_Open then 16 else 0)
           or (if E.Opening_Length > 0 then 32 else 0)
           or (if E.Opening_Left > 0 then 64 else 0);
         H.Change_Cost :=
           (if M.Free_Changes_Left > 0 then 0 else Unsigned_16 (Match.Current_Change_Cost (M)));
         H.Sfx_Event_Mask := E.Sfx_Event_Mask;
         H.Active_Clip_Id := Unsigned_16 (U32'Min (65535, E.Active_Clip_Id));
         H.Active_Reel_Id := E.Active_Reel_Id;
         H.Reaction_Voice_Id := E.Reaction_Voice_Id;
         H.Prologue_Comic := (if E.Scene = Scene_Prologue and then E.Prologue_Page.Comic then 1 else 0);
         H.Prologue_Text_Progress :=
           (if E.Scene /= Scene_Prologue or else E.Prologue_Page.Reveal_Ticks = 0 then 255
            else 255 - U8 (255 * U32 (E.Prologue_Reveal_Left) / U32 (E.Prologue_Page.Reveal_Ticks)));
         Put (H.Ruleset_Mode'Address, H.Ruleset_Mode'Position, H.Ruleset_Mode'Size / 8);
         Put (H.Match_Phase'Address, H.Match_Phase'Position, H.Match_Phase'Size / 8);
         Put (H.Story_Level'Address, H.Story_Level'Position, H.Story_Level'Size / 8);
         Put (H.Round_Index'Address, H.Round_Index'Position, H.Round_Index'Size / 8);
         Put (H.Cursor_Slot'Address, H.Cursor_Slot'Position, H.Cursor_Slot'Size / 8);
         Put (H.Tray_Count'Address, H.Tray_Count'Position, H.Tray_Count'Size / 8);
         Put (H.Hand_Count'Address, H.Hand_Count'Position, H.Hand_Count'Size / 8);
         Put (H.Active_Rule_Id'Address, H.Active_Rule_Id'Position, H.Active_Rule_Id'Size / 8);
         Put (H.Active_Rule_Swap_Cost'Address, H.Active_Rule_Swap_Cost'Position, H.Active_Rule_Swap_Cost'Size / 8);
         Put (H.Tray_Drink_Ids'Address, H.Tray_Drink_Ids'Position, H.Tray_Drink_Ids'Size / 8);
         Put (H.Tray_Intox_Delta'Address, H.Tray_Intox_Delta'Position, H.Tray_Intox_Delta'Size / 8);
         Put (H.Tray_Revealed_Mask'Address, H.Tray_Revealed_Mask'Position, H.Tray_Revealed_Mask'Size / 8);
         Put (H.Volatile_Adjacency_Mask'Address, H.Volatile_Adjacency_Mask'Position, H.Volatile_Adjacency_Mask'Size / 8);
         Put (H.Coaster_Fermentation_Turns'Address, H.Coaster_Fermentation_Turns'Position, H.Coaster_Fermentation_Turns'Size / 8);
         Put (H.Hand_Card_Ids'Address, H.Hand_Card_Ids'Position, H.Hand_Card_Ids'Size / 8);
         Put (H.Prompt_Id'Address, H.Prompt_Id'Position, H.Prompt_Id'Size / 8);
         Put (H.Prompt_Enabled'Address, H.Prompt_Enabled'Position, H.Prompt_Enabled'Size / 8);
         Put (H.Mirror_Down_Tuning'Address, H.Mirror_Down_Tuning'Position, H.Mirror_Down_Tuning'Size / 8);
         Put (H.Earned_Player_Max_Intox'Address, H.Earned_Player_Max_Intox'Position, H.Earned_Player_Max_Intox'Size / 8);
         Put (H.Active_Player_Max_Intox'Address, H.Active_Player_Max_Intox'Position, H.Active_Player_Max_Intox'Size / 8);
         Put (H.Earned_Hand_Capacity'Address, H.Earned_Hand_Capacity'Position, H.Earned_Hand_Capacity'Size / 8);
         Put (H.Active_Hand_Capacity'Address, H.Active_Hand_Capacity'Position, H.Active_Hand_Capacity'Size / 8);
         Put (H.Earned_Card_Levels'Address, H.Earned_Card_Levels'Position, H.Earned_Card_Levels'Size / 8);
         Put (H.Active_Card_Levels'Address, H.Active_Card_Levels'Position, H.Active_Card_Levels'Size / 8);
         Put (H.Ending_Unlocked_Mask'Address, H.Ending_Unlocked_Mask'Position, H.Ending_Unlocked_Mask'Size / 8);
         Put (H.Selected_Ending_Id'Address, H.Selected_Ending_Id'Position, H.Selected_Ending_Id'Size / 8);
         Put (H.Snapshot_Occupied_Mask'Address, H.Snapshot_Occupied_Mask'Position, H.Snapshot_Occupied_Mask'Size / 8);
         Put (H.Pvp_Pin'Address, H.Pvp_Pin'Position, H.Pvp_Pin'Size / 8);
         Put (H.Pvp_Connected_Mask'Address, H.Pvp_Connected_Mask'Position, H.Pvp_Connected_Mask'Size / 8);
         Put (H.Active_Bluff_Emote'Address, H.Active_Bluff_Emote'Position, H.Active_Bluff_Emote'Size / 8);
         Put (H.Earned_Seal_Mask'Address, H.Earned_Seal_Mask'Position, H.Earned_Seal_Mask'Size / 8);
         Put (H.Active_Seal_Mask'Address, H.Active_Seal_Mask'Position, H.Active_Seal_Mask'Size / 8);
         Put (H.Earned_Relic_Mask'Address, H.Earned_Relic_Mask'Position, H.Earned_Relic_Mask'Size / 8);
         Put (H.Active_Relic_Mask'Address, H.Active_Relic_Mask'Position, H.Active_Relic_Mask'Size / 8);
         Put (H.Seed_Code'Address, H.Seed_Code'Position, H.Seed_Code'Size / 8);
         Put (H.Audio_Stem_Id'Address, H.Audio_Stem_Id'Position, H.Audio_Stem_Id'Size / 8);
         Put (H.Earned_Cursed_Count'Address, H.Earned_Cursed_Count'Position, H.Earned_Cursed_Count'Size / 8);
         Put (H.Active_Cursed_Count'Address, H.Active_Cursed_Count'Position, H.Active_Cursed_Count'Size / 8);
         Put (H.Earned_Lost_Tier'Address, H.Earned_Lost_Tier'Position, H.Earned_Lost_Tier'Size / 8);
         Put (H.Active_Lost_Tier'Address, H.Active_Lost_Tier'Position, H.Active_Lost_Tier'Size / 8);
         Put (H.Earned_Candles'Address, H.Earned_Candles'Position, H.Earned_Candles'Size / 8);
         Put (H.Active_Candles'Address, H.Active_Candles'Position, H.Active_Candles'Size / 8);
         Put (H.Earned_Virtue_Count'Address, H.Earned_Virtue_Count'Position, H.Earned_Virtue_Count'Size / 8);
         Put (H.Active_Virtue_Count'Address, H.Active_Virtue_Count'Position, H.Active_Virtue_Count'Size / 8);
         Put (H.Location_State'Address, H.Location_State'Position, H.Location_State'Size / 8);
         Put (H.Triptych_Progress'Address, H.Triptych_Progress'Position, H.Triptych_Progress'Size / 8);
         Put (H.Bunny_Spots_Mask'Address, H.Bunny_Spots_Mask'Position, H.Bunny_Spots_Mask'Size / 8);
         Put (H.One_Night_Room_Visits'Address, H.One_Night_Room_Visits'Position, H.One_Night_Room_Visits'Size / 8);
         Put (H.One_Drink_Chat_Buff'Address, H.One_Drink_Chat_Buff'Position, H.One_Drink_Chat_Buff'Size / 8);
         Put (H.Key_Flags'Address, H.Key_Flags'Position, H.Key_Flags'Size / 8);
         Put (H.Tray_Consumed_Mask'Address, H.Tray_Consumed_Mask'Position, H.Tray_Consumed_Mask'Size / 8);
         Put (H.Match_Outcome'Address, H.Match_Outcome'Position, H.Match_Outcome'Size / 8);
         Put (H.Rule_Gauge'Address, H.Rule_Gauge'Position, H.Rule_Gauge'Size / 8);
         Put (H.Free_Changes_Left'Address, H.Free_Changes_Left'Position, H.Free_Changes_Left'Size / 8);
         Put (H.Ui_Cursor'Address, H.Ui_Cursor'Position, H.Ui_Cursor'Size / 8);
         Put (H.Ui_Flags'Address, H.Ui_Flags'Position, H.Ui_Flags'Size / 8);
         Put (H.Change_Cost'Address, H.Change_Cost'Position, H.Change_Cost'Size / 8);
         Put (H.Sfx_Event_Mask'Address, H.Sfx_Event_Mask'Position, H.Sfx_Event_Mask'Size / 8);
         Put (H.Active_Clip_Id'Address, H.Active_Clip_Id'Position, H.Active_Clip_Id'Size / 8);
         Put (H.Active_Reel_Id'Address, H.Active_Reel_Id'Position, H.Active_Reel_Id'Size / 8);
         Put (H.Reaction_Voice_Id'Address, H.Reaction_Voice_Id'Position, H.Reaction_Voice_Id'Size / 8);
         Put (H.Player_Level'Address, H.Player_Level'Position, 1);
         Put (H.Victory_Wait'Address, H.Victory_Wait'Position, 1);
         Put (H.Player_XP'Address, H.Player_XP'Position, 2);
         Put (H.Next_Level_XP'Address, H.Next_Level_XP'Position, 2);
         Put (H.First_Win_Line'Address, H.First_Win_Line'Position, 1);
         Put (H.Search_After_Loss'Address, H.Search_After_Loss'Position, 1);
         Put (H.Prologue_Text_Progress'Address, H.Prologue_Text_Progress'Position, 1);
         Put (H.Prologue_Comic'Address, H.Prologue_Comic'Position, 1);
         return OK;
      end;
   end Query_Hud;
end OpenReflux.FFI;
