with Interfaces;
with OpenReflux.RNG;
with OpenReflux.Bar3D;
with OpenReflux.Search_Reference;

package OpenReflux.Save is
   use Interfaces;
   type Save_Blob is array (Natural range 0 .. 2559) of Unsigned_8;
   subtype Snapshot_Slot_Index is Natural range 0 .. 7;
   Lv1_Fresh_Start : constant Snapshot_Slot_Index := 0;
   Lv2_Start : constant Snapshot_Slot_Index := 1;
   Lv3_Start : constant Snapshot_Slot_Index := 2;
   Lv3_Post_First_Overkill_Room : constant Snapshot_Slot_Index := 3;
   Lv3_Both_Keys_Stool_Choice : constant Snapshot_Slot_Index := 4;
   Lv4_Start : constant Snapshot_Slot_Index := 5;
   Lv4_Final_Two_Glasses : constant Snapshot_Slot_Index := 6;
   Restroom_Overkill_Stairs : constant Snapshot_Slot_Index := 7;
   type Relic_Array is array (Natural range 0 .. 2) of Unsigned_8;
   type Slot_Label is array (Natural range 0 .. 63) of Unsigned_8;
   type Run_Snapshot is record
      Bottles : RNG.Stream_Words := [others => 0];
      Bag : RNG.Card_Bag_State;
      Story_Stage : Natural range 1 .. 6 := 1;
      Round_Index : Natural range 0 .. 98 := 0;
      Location : Location_Kind := Loc_Bar;
      Difficulty : Difficulty_Mode := Diff_Straight;
      Max_Intox_Delta : Integer_16 := 0;
      Cursed_Count, Lost_Tier, Candles_Left : Natural range 0 .. 3 := 0;
      Virtue_Count : Natural range 0 .. 7 := 0;
      Key_Flags : Unsigned_8 := 0;
      Room_Visits : Natural range 0 .. 3 := 0;
      Triptych_Progress : Natural range 0 .. 3 := 0;
      Chat_Buff : Boolean := False;
      Souls_Swallowed : Unsigned_64 := 0;
      Relics : Relic_Array := [others => 0];
      Seal_Mask : Unsigned_8 := 0;
      Has_Lost_This_Run, Occupied : Boolean := False;
      In_Match_Checkpoint_Pad : Unsigned_8 := 0;
      Search_After_Loss : Boolean := False;
      Stored_Search : Search_Reference.Stored_Reference := Search_Reference.Empty_Stored;
   end record;
   type Snapshot_Array is array (Snapshot_Slot_Index) of Run_Snapshot;
   type Hof_Entry is record
      Score : Unsigned_16 := 0;
      Meta : Unsigned_8 := 0;
      Rounds : Unsigned_8 := 0;
      Ymd_Compact : Unsigned_16 := 0;
   end record;
   type Hof_Array is array (Natural range 0 .. 7) of Hof_Entry;
   type Save_State is record
      Mode : Ruleset_Mode := Classic_101;
      Strong_1_5x_Unlocked : Boolean := False;
      Monotonic_Generation : Unsigned_32 := 0;
      Total_XP_Drunk : Unsigned_32 := 0;
      Player_Level : Player_Lvl := 1;
      Earned_Candles : Candle_Count := 0;
      Persistent_Coins : Coin_Balance := 0;
      Endings_Unlocked_Mask : Unsigned_16 := 0;
      Achievements_Unlocked_Mask, Earned_Souls_Bitset : Unsigned_64 := 0;
      Goddess_Fragment_Ever_Seen : Boolean := False;
      Lust_Tip : Boolean := False;
      Seals_Highest_Cleared : Seal_Tier := 0;
      Seen_Riveder, Darling_Died_Unlocked : Boolean := False;
      Earned_Cursed_Count, Earned_Lost_Tier : Natural range 0 .. 3 := 0;
      Earned_Virtue_Count : Natural range 0 .. 7 := 0;
      Win_Count, Overkill_Count : Unsigned_32 := 0;
      Trick_Ranks : Card_Level_Array := [others => 0];
      Soul_Trick_Ranks : Card_Level_Array := [others => 0];
      Active : Run_Snapshot;
      Label : Slot_Label := [others => 0];
      Snapshots : Snapshot_Array;
      Snapshot_Occupied_Mask : Unsigned_8 := 0;
      -- Save v5 byte offsets.
      Next_Round_Soul_Flags : Unsigned_8 := 0; -- 0x2D: Blessed, Drunkard, Miser, Intolerant in bits 0..3
      Stat_Soul_Offer_Id : Unsigned_8 := 0;    -- 0x2E: none, Virtue 1..7, Lost I..III
      Buff_Soul_Offer_Id : Unsigned_8 := 0;    -- 0x2F: none or Blessed through Intolerant (1..4)
      Cursed_Offer_Claimed : Unsigned_8 := 0;  -- 0x30: 0 or 1
      Virtue_Earned_Mask : Unsigned_8 := 0;    -- 0x31: bits 0..6
      Search_Used_And_Cap : Unsigned_8 := 0;   -- 0x32: used in low nibble, capacity in high nibble
      Shop_Seed_Offset : Unsigned_8 := 0;      -- 0x33
      Puzzle_Solved_Mask : Unsigned_32 := 0;   -- 0x75..0x78
      Ascension_Unlocked : Unsigned_8 := 0;    -- 0x79
      Active_Ascension : Unsigned_8 := 0;      -- 0x7A
      Ai_Personality : Unsigned_8 := 0;        -- 0x7B
      Visual_Shader_Mode : Unsigned_8 := 0;    -- 0x7C
      Mutator_Mask : Unsigned_16 := 0;         -- 0x7D..0x7E
      Speed_Clock_Sec : Unsigned_8 := 0;       -- 0x7F
      Endless_Best_Round : Unsigned_16 := 0;   -- 0x80..0x81
      Daily_Last_Ymd : Unsigned_32 := 0;       -- 0x82..0x85
      Daily_Best_Score : Unsigned_16 := 0;     -- 0x86..0x87
      Hall_Of_Fame : Hof_Array;               -- 0x88..0xB7
      Trophies_Mask : Unsigned_16 := 0;        -- 0xB8..0xB9
   end record;
   procedure Init_Fresh (Save : out Save_State; Mode : Ruleset_Mode);
   procedure Encode_Save (Save : in out Save_State; Blob : out Save_Blob);
   -- In out is required to preserve the caller's state on corruption.
   procedure Decode_Save (Blob : Save_Blob; Save : in out Save_State; OK : out Boolean);
   function Known_Trick_Rank (Save : Save_State; Card : Card_Id) return Card_Tier;
   procedure Reveal_Trick (Save : in out Save_State; Card : Card_Id; Rank : Card_Tier);
   procedure Capture_Snapshot (Save : in out Save_State; Slot : Snapshot_Slot_Index);
   procedure Restore_Snapshot (Save : in out Save_State; Slot : Snapshot_Slot_Index; OK : out Boolean);
   procedure Unlock_Ending (Save : in out Save_State; Ending : Ending_Id);
   function Is_Ending_Unlocked (Save : Save_State; Ending : Ending_Id) return Boolean;
   type Stool_Choice is (Open_Door, Close_Hell_Fear, Close_Hell_Swallow);
   procedure Evaluate_Stool_Choice (Save : in out Save_State; Choice : Stool_Choice; Triggered : out Boolean; Ending : out Ending_Id);
   procedure Evaluate_Lv4_Final_Glasses (Save : in out Save_State; Wins : Natural; Close_Hell : Boolean; Triggered : out Boolean; Ending : out Ending_Id);
   procedure Evaluate_Ending_After_Match (Save : in out Save_State; Player_Intox, Player_Max_Intox : Integer; Entering_Glass_Pick, Won : Boolean; Triggered : out Boolean; Ending : out Ending_Id);
   -- Bar interactions resolve their random and ordered predicates in Bar3D.
   procedure Apply_Bar_Ending (Save : in out Save_State; Bar : Bar3D.Bar3D_State; Triggered : out Boolean; Ending : out Ending_Id);
end OpenReflux.Save;
