with Interfaces;
with System;

package OpenReflux.Pak is
   subtype U32 is Interfaces.Unsigned_32;
   subtype U64 is Interfaces.Unsigned_64;
   Max_Entries : constant := 512;
   Max_Cues : constant := 512;

   type Video_Cue is record
      Reel_Id, Clip_Id : U32 := 0;
      Start_PTS, Outcome_PTS, End_PTS : U64 := 0;
      Sps_Pps_Offset, Idr_Nal_Offset, End_Byte_Offset : U64 := 0;
      Flags : U32 := 0;
   end record;
   type Pak_State is private;

   --  CRC can be continued across discontiguous buffers by passing the prior result.
   --  The caller must supply a readable address range that does not wrap.
   function CRC32C (Base_Addr : System.Address; Byte_Len : U64;
                    Initial : U32 := 0) return U32;
   procedure Mount (State : out Pak_State; Base_Addr : System.Address;
                    Byte_Len : U64; OK : out Boolean);
   procedure Lookup_Cue (State : Pak_State; Reel_Id, Clip_Id : U32;
                         Found : out Boolean; Cue : out Video_Cue);
   procedure Resolve_Cue_By_PTS (State : Pak_State; Reel_Id : U32; Start_PTS : U64;
                                 Found : out Boolean; Byte_Addr : out System.Address;
                                 Byte_Len : out U64);
   procedure Lookup_Asset (State : Pak_State; Kind, Asset_Id : U32;
                           Found : out Boolean; Offset, Size : out U64;
                           P0, P1 : out U32);
   type Player_Level_Row is record
      Straight_XP, Strong_XP : U32 := 0;
      Alcohol_Max : Natural := 0;
      Hand_Limit : Hand_Slot := 3;
   end record;
   type Player_Levels is array (Player_Lvl) of Player_Level_Row;
   function Read_Player_Levels (State : Pak_State) return Player_Levels;
   type Hand_Frames is array (Natural range 0 .. 63) of Interfaces.Unsigned_8;
   type Hand_Timing is record
      FPS, Hold_Ticks, Sound_Ticks, Alcohol_Ticks : U32 := 0;
      Toast_Count, Drink_Count : U32 := 0;
      Strong_Min : Positive := 4;
      Toast, Drink : Hand_Frames := [others => 0];
   end record;
   function Read_Hand_Timing (State : Pak_State) return Hand_Timing;
   Soul_Reel : constant U32 := 5;
   Soul_Prayer : constant U32 := 1;
   type Soul_Acquisition is record
      Prayer_Ticks, Frames, Sip_Tick, Result_Tick : U32 := 0;
   end record;
   function Read_Soul_Acquisition (State : Pak_State) return Soul_Acquisition;
   function Battle_Stem (State : Pak_State; Level, Alcohol, Fallback : U32) return U32;
   function Search_Stem (State : Pak_State; Level, Fallback : U32) return U32;
   type Bar_Exchange is record
      First, Second : Interfaces.Unsigned_8 := 0;
   end record;
   function Select_Bar_Exchange
     (State : Pak_State; Level, Table_Level, Flags : Interfaces.Unsigned_8;
      Entropy : U64) return Bar_Exchange;
   Bar_Reel : constant U32 := 3;
   Painting_Reel : constant U32 := 6;
   Extras_Reel : constant U32 := 7;
   Ending_Bgm_Base : constant U32 := 16#6_0000#;
   type Ending_Header is record
      UE_Index, Heading_Kind : Interfaces.Unsigned_8 := 0;
      First_Page, Page_Count : Interfaces.Unsigned_16 := 0;
      Title_Line, Call_Line, Call_Voice, Heading_Line : Interfaces.Unsigned_16 := 0;
   end record;
   type Ending_Headers is array (Ending_Count_Index) of Ending_Header;
   type Ending_Catalog is record
      Offset : U64 := 0;
      Total_Pages : Interfaces.Unsigned_16 := 0;
      Count : Natural range 0 .. 11 := 0;
      Headers : Ending_Headers := [others => (others => <>)];
   end record;
   type Ending_Page is record
      Panel_Id : Interfaces.Unsigned_16 := 0;
      Video_Reel, Flags : Interfaces.Unsigned_8 := 0;
      Video_Clip, Line_Id, Voice_Id, Ticks, Bgm_Id : Interfaces.Unsigned_16 := 0;
      Sfx_Id, Caption_Y_Pct : Interfaces.Unsigned_8 := 0;
   end record;
   function Read_Ending_Catalog (State : Pak_State) return Ending_Catalog;
   function Read_Ending_Page (State : Pak_State; Catalog : Ending_Catalog;
                              Page_Index : Interfaces.Unsigned_16) return Ending_Page;
   Painting_Music : constant U32 := 16#5_0010#;
   subtype Painting_Index is Natural range 1 .. 3;
   subtype Painting_Line is Interfaces.Unsigned_8 range 0 .. 48;
   type Painting_Dialogue is record
      First, Last : Painting_Line := 0;
   end record;
   type Painting_Catalog is array (Painting_Index) of Painting_Dialogue;
   function Read_Paintings (State : Pak_State) return Painting_Catalog;
   subtype Bar_Key is Natural range 0 .. 2;
   subtype Story_Key is Bar_Key range 1 .. 2;
   type Key_Offer is record
      Wins : Natural range 0 .. 12 := 0;
      Hand_Bonus : Natural range 0 .. 3 := 0;
   end record;
   type Bar_Keys is array (Story_Key) of Key_Offer;
   function Read_Bar_Keys (State : Pak_State) return Bar_Keys;
   type Key_Prayer is record
      Ticks, Sound_Delay : U32 := 0;
   end record;
   type Key_Prayers is array (Story_Key) of Key_Prayer;
   function Read_Key_Prayers (State : Pak_State) return Key_Prayers;
   Key_Reveal_Clip : constant U32 := 4;
   type Key_Reveal_Info is record
      Cue_Delay, Sound_Delay, Picture_Tick, Picture_Fade : U32 := 0;
   end record;
   function Read_Key_Reveal (State : Pak_State) return Key_Reveal_Info;

   subtype Key_Talk_Index is Interfaces.Unsigned_8 range 0 .. 34;
   type Key_Talk_Row is record
      Line, First_Choice, Second_Choice : Interfaces.Unsigned_8 := 0;
      Next_Row, Alternate : Key_Talk_Index := 0;
   end record;
   type Key_Talk_Rows is array (Key_Talk_Index range 1 .. Key_Talk_Index'Last) of Key_Talk_Row;
   type Key_Talk_Starts is array (Story_Key) of Key_Talk_Index;
   type Key_Talk_Intro is record
      X, Z, Yaw, Pitch : Float := 0.0;
      Fade_Out, Hold, Fade_In : U32 := 0;
   end record;
   type Key_Talk is record
      Intro : Key_Talk_Intro;
      First : Key_Talk_Starts := [others => 0];
      Rows : Key_Talk_Rows := [others => (others => <>)];
   end record;
   function Read_Key_Talk (State : Pak_State) return Key_Talk;
   function Bar_Motion_Clip (State : Pak_State; Line : Interfaces.Unsigned_8) return U32;
   function Result_Clip (State : Pak_State; Level, Alcohol : U32;
                         Strong, Tenth_Round : Boolean) return U32;

   type Fam_Anim_Kind is
     (Fam_Idle, Fam_Cheers, Fam_Drink_Weak, Fam_Drink_Strong,
      Fam_Suggest, Fam_Suggest_Yes);
   type Fam_Clip_Ref is record
      Reel : Interfaces.Unsigned_8 := 0;
      Clip : U32 := 0;
   end record;
   type Fam_Special_Clips is record
      Final_Cheers, Final_Drink, Final_Result : Fam_Clip_Ref;
      Win_A, Win_B, Overkill_Low, Overkill_High : Fam_Clip_Ref;
   end record;
   function Select_Fam_Clip
     (State : Pak_State; Kind : Fam_Anim_Kind;
      Level, Alcohol : U32; Tenth_Round : Boolean) return Fam_Clip_Ref;
   function Read_Fam_Specials (State : Pak_State) return Fam_Special_Clips;

   type Ground_Bounds is array (Natural range 0 .. 3) of Float;
   type Prologue_Walk is record
      Enabled : Boolean := False;
      X, Y, Z, Yaw, Pitch : Float := 0.0;
      Trigger, Wall : Ground_Bounds := [others => 0.0];
      Wave_Row, Wave_Frames : Interfaces.Unsigned_8 := 0;
      Wave_Ticks : U32 := 0;
   end record;
   function Read_Prologue_Walk (State : Pak_State) return Prologue_Walk;
   type Prologue_Info is record
      Total, First_End : Interfaces.Unsigned_8 := 0;
      Offset, Presentation : U64 := 0;
      Transitions : Boolean := False;
   end record;
   type Prologue_Page is record
      Clip : U32 := 0;
      Line : Interfaces.Unsigned_8 := 0;
      Voice : Boolean := False;
      Ticks, Stem : U32 := 0;
      Sounds : Interfaces.Unsigned_16 := 0;
      Blackout, Fade_Ticks, Reveal_Ticks : Interfaces.Unsigned_8 := 0;
      Comic : Boolean := False;
   end record;
   function Read_Prologue (State : Pak_State) return Prologue_Info;
   function Read_Prologue_Page (State : Pak_State; Info : Prologue_Info;
                                Row : Interfaces.Unsigned_8) return Prologue_Page;
   Victory_Reel : constant U32 := 4;
   type Victory_Cues is record
      Standby, Reaction : Video_Cue;
   end record;
   function Read_Victory (State : Pak_State; Chapter, Alcohol : U32; Tenth_Round : Boolean)
                          return Victory_Cues;
   type First_Win_Info is record
      Offset : U64 := 0;
      Total, Duel_End : Interfaces.Unsigned_8 := 0;
      Music, Sting : Boolean := False;
      Summary_Wait, Search_Wait : U32 := 60;
      Search_Fade : U32 := 30;
   end record;
   type First_Win_Page is record
      Clip : U32 := 0;
      Line : Interfaces.Unsigned_8 := 0;
      Automatic : Boolean := False;
      Ticks : U32 := 0;
   end record;
   function Read_First_Win (State : Pak_State) return First_Win_Info;
   function Read_First_Win_Page (State : Pak_State; Info : First_Win_Info; Row : Interfaces.Unsigned_8)
                                 return First_Win_Page;
   type Reaction_Voice is record
      Track : Interfaces.Unsigned_8 := 0;
      Tick : U64 := 0;
   end record;
   function Find_Reaction_Voice (State : Pak_State; Clip, Level : U32;
                                 Length, Entropy : U64) return Reaction_Voice;
private
   type Toc_Entry is record
      Kind, Id : U32 := 0;
      Offset, Size : U64 := 0;
      P0, P1, CRC : U32 := 0;
   end record;
   type Toc_Array is array (Positive range 1 .. Max_Entries) of Toc_Entry;
   type Cue_Array is array (Positive range 1 .. Max_Cues) of Video_Cue;
   type Pak_State is record
      Base : System.Address := System.Null_Address;
      Length : U64 := 0;
      Entry_Count : Natural range 0 .. Max_Entries := 0;
      Cue_Count : Natural range 0 .. Max_Cues := 0;
      Entries : Toc_Array := [others => (others => <>)];
      Cues : Cue_Array := [others => (others => <>)];
      Mounted : Boolean := False;
   end record;
end OpenReflux.Pak;
