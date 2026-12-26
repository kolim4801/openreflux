with Interfaces;
with Interfaces.C;
with System;

package OpenReflux.FFI is
   use Interfaces;
   subtype Size_T is Interfaces.C.size_t;
   subtype C_Float is Interfaces.C.C_float;
   type U8_Array_2 is array (0 .. 1) of Unsigned_8 with Convention => C;
   type U8_Array_3 is array (0 .. 2) of Unsigned_8 with Convention => C;
   type U8_Array_5 is array (0 .. 4) of Unsigned_8 with Convention => C;
   type I16_Array_5 is array (0 .. 4) of Integer_16 with Convention => C;
   type U8_Array_8 is array (0 .. 7) of Unsigned_8 with Convention => C;
   type U16_Array_8 is array (0 .. 7) of Unsigned_16 with Convention => C;
   type U8_Array_10 is array (0 .. 9) of Unsigned_8 with Convention => C;
   type U8_Array_12 is array (0 .. 11) of Unsigned_8 with Convention => C;
   type U8_Array_32 is array (0 .. 31) of Unsigned_8 with Convention => C;
   type Char_Array_8 is array (0 .. 7) of Interfaces.C.char with Convention => C;
   type Char_Array_12 is array (0 .. 11) of Interfaces.C.char with Convention => C;
   type Float_Array_3 is array (0 .. 2) of C_Float with Convention => C;

   type Mmap_View is record
      Base_Ptr : System.Address;
      Byte_Length : Size_T;
   end record with Convention => C;
   type Input_Frame is record
      Move_X, Move_Y, Look_Yaw_Delta, Look_Pitch_Delta : C_Float;
      Buttons_Pressed : Unsigned_32;
      Cursor_Slot, Turbo_Hold : Unsigned_8;
   end record with Convention => C;
   type Video_Cue is record
      Reel_Id : Unsigned_32;
      Start_Idr_Pts, End_Pts, Outcome_Idr_Pts : Unsigned_64;
      Loop_Clip, Playback_Rate_Q4 : Unsigned_8;
   end record with Convention => C;
   type Pvp_Cmd is record
      Msg_Type, Seat_Id, Arg_Primary, Arg_Secondary : Unsigned_8;
      Session_Token : Unsigned_32;
   end record with Convention => C;
   type Render_State is record
      Scene_Mode, Prologue_Light : Unsigned_8;
      Player_Intox, Player_Max_Intox, Femme_Intox, Femme_Max_Intox : Integer_16;
      Coins : Unsigned_16;
      Candles, Tray_Count, Rim_Glow_Warn, Prologue_Walk_Hint : Unsigned_8;
      Drunk_Shader_Pct, Audio_Muffle_Pct : C_Float;
      Cam_Pos : Float_Array_3;
      Cam_Yaw_Rad, Cam_Pitch_Rad : C_Float;
      Prologue_Sounds : Unsigned_16;
      Scene_Blackout, Prologue_Wave_Frame : Unsigned_8;
      Active_Video : Video_Cue;
   end record with Convention => C;
   type Hud_State is record
      Ruleset_Mode, Match_Phase, Story_Level, Round_Index : Unsigned_8;
      Cursor_Slot, Tray_Count, Hand_Count, Active_Rule_Id : Unsigned_8;
      Active_Rule_Swap_Cost : Unsigned_16;
      Tray_Drink_Ids : U8_Array_5;
      Tray_Intox_Delta : I16_Array_5;
      Tray_Revealed_Mask, Volatile_Adjacency_Mask : Unsigned_8;
      Coaster_Fermentation_Turns : U8_Array_5;
      Hand_Card_Ids : U8_Array_10;
      Prompt_Id : Unsigned_16;
      Prompt_Enabled, Mirror_Down_Tuning : Unsigned_8;
      Earned_Player_Max_Intox, Active_Player_Max_Intox : Integer_16;
      Earned_Hand_Capacity, Active_Hand_Capacity : Unsigned_8;
      Earned_Card_Levels, Active_Card_Levels : U8_Array_12;
      Ending_Unlocked_Mask : Unsigned_16;
      Selected_Ending_Id, Snapshot_Occupied_Mask : Unsigned_8;
      Pvp_Pin : Unsigned_32;
      Pvp_Connected_Mask, Active_Bluff_Emote : Unsigned_8;
      Earned_Seal_Mask, Active_Seal_Mask : Unsigned_8;
      Prologue_Text_Progress, Prologue_Comic : Unsigned_8;
      Earned_Relic_Mask, Active_Relic_Mask : Unsigned_64;
      Seed_Code : Char_Array_8;
      Audio_Stem_Id : Unsigned_32;
      Earned_Cursed_Count, Active_Cursed_Count : Unsigned_8;
      Earned_Lost_Tier, Active_Lost_Tier : Unsigned_8;
      Earned_Candles, Active_Candles : Unsigned_8;
      Earned_Virtue_Count, Active_Virtue_Count : Unsigned_8;
      Location_State, Triptych_Progress, Bunny_Spots_Mask : Unsigned_8;
      One_Night_Room_Visits, One_Drink_Chat_Buff, Key_Flags : Unsigned_8;
      Tray_Consumed_Mask : Unsigned_8;
      Match_Outcome : Unsigned_8;
      Rule_Gauge : Unsigned_8;
      Free_Changes_Left : Unsigned_8;
      Ui_Cursor : Unsigned_8;
      Ui_Flags : Unsigned_8;
      Change_Cost : Unsigned_16;
      Sfx_Event_Mask : Unsigned_16;
      Active_Clip_Id : Unsigned_16;
      Active_Reel_Id : Unsigned_8;
      Reaction_Voice_Id, Player_Level, Victory_Wait : Unsigned_8;
      Player_XP, Next_Level_XP : Unsigned_16;
      First_Win_Line, Search_After_Loss : Unsigned_8;
   end record with Convention => C;
   type Game_Menu_State is record
      Menu_Page, Menu_Cursor : Unsigned_8;
      Camera_Speed, Walking_Speed, Invert_Camera_Y, Render_Resolution : Unsigned_8;
   end record with Convention => C;

   type Host_Settings is record
      Master_Volume, Bgm_Volume, Sfx_Volume, Voice_Volume : Unsigned_8;
      Fullscreen, Bloom_Enabled, Rumble_Enabled, Show_Fps : Unsigned_8;
      Language_Index, Visual_Shader_Mode, Room_Reverb, Pad2 : Unsigned_8;
   end record with Convention => C;

   type Ending_Scene_State is record
      Active, Ending_Id, UE_Ending_Idx, Heading_Kind : Unsigned_8;
      Flags, Fade_Alpha, Caption_Y_Pct, Sfx_Id : Unsigned_8;
      Panel_Id, Line_Id, Voice_Id, Title_Line_Id : Unsigned_16;
      Call_Line_Id, Call_Voice_Id, Page_Index, Page_Count : Unsigned_16;
      Trick_Sfx_Card, Pad0 : Unsigned_8;
      Heading_Line_Id : Unsigned_16;
   end record with Convention => C;

   type Ui_Extra_State is record
      Difficulty, Turn_Number, Starting_Cards, Prev_Player_Level : Unsigned_8;
      Prev_Max_Intox, Prev_Hand_Limit, Prev_Candles, Language_Index : Unsigned_8;
      Active_Vfx_Kind, Active_Vfx_Slot, Active_Vfx_Frame, Active_Cutin_Kind : Unsigned_8;
      Cutin_Sfx_Pulse, Challenge_Base, Challenge_Specials, Challenge_Mult_X10 : Unsigned_8;
      Challenge_Bonus, Ghost_Icons_Mask : Unsigned_16;
      Tips_Unlocked_Mask : Unsigned_32;
   end record with Convention => C;

   type Key_Dialogue_Choice is record
      First, Second, Selected : Interfaces.Unsigned_8;
   end record with Convention => C;
   function Query_Key_Choice (Choice_Ptr : System.Address) return Interfaces.Unsigned_8
     with Export, Convention => C, External_Name => "openreflux_ada_query_key_choice";

   type Search_Offer_UI is record
      Enabled, Available, Focus, Drink : Unsigned_8;
      Price : Unsigned_16;
      Acquisition, Sound_Events, Rank, Key : Unsigned_8;
   end record with Convention => C;

   type Bar_Soul_UI is record
      Active_Kind, Soul_Id, Stat_Spot_Mask, Focused_Extra_Spot : Unsigned_8;
      Stat_Soul_Id, Buff_Soul_Id, Cursed_Soul_Tier, Next_Round_Buff_Mask : Unsigned_8;
      Active_Price : Unsigned_16;
      Search_Remaining, Search_Capacity, Virtue_Max_Bonus, Cursed_Max_Bonus, Pad0, Pad1 : Unsigned_8;
   end record with Convention => C, Size => 16 * System.Storage_Unit;

   type V2_State is record
      Run_Kind, Ascension_Level, Ascension_Unlocked, AI_Personality, AI_Tell_Emote, Speed_Clock_Sec : Unsigned_8;
      Turn_Clock_MS, Mutator_Mask : Unsigned_16;
      Active_Rule2_Id, Visual_Shader_Mode, Unlocked_Shader_Mask, Puzzle_Index : Unsigned_8;
      Puzzle_Total, Puzzle_Status, Puzzle_Hint_Open, Reverse_Boss_Active : Unsigned_8;
      Pad_A : U8_Array_2;
      Puzzle_Solved_Mask : Unsigned_32;
      Pass_Play_Turn, Crowd_Vote_Active : Unsigned_8;
      Crowd_Vote_Counts, Shop_Relics, Shop_Prices, Equipped_Relics : U8_Array_3;
      Restroom_Pitstop_Open, Run_Grade : Unsigned_8;
      Run_Score, Endless_Best_Round : Unsigned_16;
      Daily_Ymd : Unsigned_32;
      Daily_Best_Score, Trophies_Mask : Unsigned_16;
      Receipt_Code : Char_Array_12;
      Hof_Scores : U16_Array_8;
      Hof_Meta, Hof_Rounds : U8_Array_8;
      Pad : U8_Array_32;
   end record with Convention => C, Size => 128 * System.Storage_Unit;

   function Mount_Search_Reference (View_Ptr : System.Address) return Unsigned_8
     with Export, Convention => C, External_Name => "openreflux_ada_mount_search_reference";
   function Import_Search_Reference (View_Ptr : System.Address) return Unsigned_8
     with Export, Convention => C, External_Name => "openreflux_ada_import_search_reference";
   function Import_Profile (View_Ptr : System.Address) return Unsigned_8
     with Export, Convention => C, External_Name => "openreflux_ada_import_profile";
   function Query_Search_Offer (Offer_Ptr : System.Address) return Unsigned_8
     with Export, Convention => C, External_Name => "openreflux_ada_query_search_offer";
   function Query_Bar_Soul (Out_Ptr : System.Address) return Unsigned_8
     with Export, Convention => C, External_Name => "openreflux_ada_query_bar_soul";
   function Query_V2 (Out_Ptr : System.Address) return Unsigned_8
     with Export, Convention => C, External_Name => "openreflux_ada_query_v2";
   function V2_Action (Cmd, Arg0, Arg1 : Unsigned_8; Arg2 : Unsigned_32) return Unsigned_8
     with Export, Convention => C, External_Name => "openreflux_ada_v2_action";

   function Init (Arena : System.Address; Arena_Bytes : Size_T;
                  Ruleset_Mode : Unsigned_8; Seed : Unsigned_64;
                  Save_Bytes : System.Address; Save_Length : Size_T) return Unsigned_8
     with Export, Convention => C, External_Name => "openreflux_ada_init";
   function Mount_Pak (View_Ptr : System.Address) return Unsigned_8
     with Export, Convention => C, External_Name => "openreflux_ada_mount_pak";
   function Tick_60Hz (Input_Ptr, Render_Ptr : System.Address) return Unsigned_8
     with Export, Convention => C, External_Name => "openreflux_ada_tick_60hz";
   function Tick_Frame (Input_Ptr, Render_Ptr : System.Address; Bar_Walk_DT : C_Float) return Unsigned_8
     with Export, Convention => C, External_Name => "openreflux_ada_tick_frame";

   function Apply_Pvp_Cmd (Cmd_Ptr : System.Address) return Unsigned_8
     with Export, Convention => C, External_Name => "openreflux_ada_apply_pvp_cmd";
   function Build_Pvp_Json (Seat_Id : Unsigned_8; Buffer : System.Address;
                            Capacity : Size_T; Out_Length_Ptr : System.Address) return Unsigned_8
     with Export, Convention => C, External_Name => "openreflux_ada_build_pvp_json";
   function Set_Mirror_Loadout (Cursed, Lost, Candles, Virtue : Unsigned_8) return Unsigned_8
     with Export, Convention => C, External_Name => "openreflux_ada_set_mirror_loadout";
   function Query_Save_Revision (Out_Ptr : System.Address) return Unsigned_8
     with Export, Convention => C, External_Name => "openreflux_ada_save_revision";
   function Export_Save (Buffer : System.Address; Capacity : Size_T) return Unsigned_8
     with Export, Convention => C, External_Name => "openreflux_ada_export_save";
   function Query_Hud (Hud_Ptr : System.Address; Hud_Bytes : Size_T) return Unsigned_8
     with Export, Convention => C, External_Name => "openreflux_ada_query_hud";
   function Query_Player_Hand (Texture_Ptr : System.Address) return Unsigned_8
     with Export, Convention => C, External_Name => "openreflux_ada_query_player_hand";
   function Query_Menu (Menu_Ptr : System.Address) return Unsigned_8
     with Export, Convention => C, External_Name => "openreflux_ada_query_menu";
   function Query_Ending_Scene (Scene_Ptr : System.Address) return Unsigned_8
     with Export, Convention => C, External_Name => "openreflux_ada_query_ending_scene";
   function Query_Ui_Extra (Extra_Ptr : System.Address) return Unsigned_8
     with Export, Convention => C, External_Name => "openreflux_ada_query_ui_extra";
   function Menu_Pointer (Row, Action : Unsigned_8) return Unsigned_8
     with Export, Convention => C, External_Name => "openreflux_ada_menu_pointer";
   function Set_Render_Resolution (Resolution : Unsigned_8) return Unsigned_8
     with Export, Convention => C, External_Name => "openreflux_ada_set_render_resolution";
   function Query_Host_Settings (Out_Ptr : System.Address) return Unsigned_8
     with Export, Convention => C, External_Name => "openreflux_ada_query_host_settings";
   function Set_Host_Settings (In_Ptr : System.Address) return Unsigned_8
     with Export, Convention => C, External_Name => "openreflux_ada_set_host_settings";
   function Load_Snapshot (Slot : Unsigned_8) return Unsigned_8
     with Export, Convention => C, External_Name => "openreflux_ada_load_snapshot";
   function Resolve_Video_Slice (Cue_Ptr, Slice_Ptr : System.Address) return Unsigned_8
     with Export, Convention => C, External_Name => "openreflux_ada_resolve_video_slice";
end OpenReflux.FFI;
