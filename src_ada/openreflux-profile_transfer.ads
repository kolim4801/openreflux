with Interfaces;
with OpenReflux.Search_Reference;

package OpenReflux.Profile_Transfer is
   use Interfaces;
   Header_Size : constant := 128;
   Max_File_Size : constant := Header_Size + Search_Reference.Max_File_Size;
   Rank_V_Mask : constant Unsigned_64 := 16#0000_0004_2108_4210#;

   type Profile_Data is record
      Valid, Has_Search, Search_After_Loss, Lust_Tip, Fragment_Seen : Boolean := False;
      Strong_Unlocked, Chat_Buff, Has_Lost_This_Run, Difficulty_Strong : Boolean := False;
      Coins : Coin_Balance := 0;
      Endings_Mask : Unsigned_16 := 0;
      Total_XP, Win_Count : Unsigned_32 := 0;
      Player_Level : Player_Lvl := 1;
      Earned_Candles, Active_Candles : Candle_Count := 0;
      Story_Stage : Natural range 1 .. 5 := 1;
      Round_Index : Natural range 0 .. 98 := 0;
      Key_Flags : Unsigned_8 := 0;
      Room_Visits, Earned_Cursed, Earned_Lost, Triptych_Progress : Natural range 0 .. 3 := 0;
      Earned_Virtue : Natural range 0 .. 7 := 0;
      Virtue_Mask, Next_Round_Buffs, Pending_Rank5_Boosts : Unsigned_8 := 0;
      Earned_Souls_Mask, Active_Souls_Mask : Unsigned_64 := 0;
      Trick_Ranks, Soul_Trick_Ranks : Card_Level_Array := [others => 0];
      Stat_Soul_Offer_Id, Buff_Soul_Offer_Id, Search_Used_And_Cap : Unsigned_8 := 0;
      Max_Intox_Delta : Integer_16 := 0;
      Location : Location_Kind := Loc_Bar;
      Search : Search_Reference.Reference;
      Stored_Search : Search_Reference.Stored_Reference := Search_Reference.Empty_Stored;
   end record;

   function Read (Data : Search_Reference.Bytes) return Profile_Data;
end OpenReflux.Profile_Transfer;
