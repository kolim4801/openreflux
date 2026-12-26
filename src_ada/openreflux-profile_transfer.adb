package body OpenReflux.Profile_Transfer is
   function Read (Data : Search_Reference.Bytes) return Profile_Data is
      use type Search_Reference.Bytes;
      Invalid : constant Profile_Data := (others => <>);
      P : Profile_Data;
      function B (I : Natural) return Unsigned_8 is (Data (Data'First + I));
      function Word (I : Natural) return Natural is (Natural (B (I)) + 256 * Natural (B (I + 1)));
      function Dword (I : Natural) return Unsigned_32 is
        (Unsigned_32 (Word (I)) or Shift_Left (Unsigned_32 (Word (I + 2)), 16));
      function Qword (I : Natural) return Unsigned_64 is
        (Unsigned_64 (Dword (I)) or Shift_Left (Unsigned_64 (Dword (I + 4)), 32));
      function Flag (Mask : Unsigned_8) return Boolean is ((B (4) and Mask) /= 0);
      Adjustment : Integer;
      Virtues : Natural := 0;
   begin
      if Data'Length not in Header_Size .. Max_File_Size
        or else Data (Data'First .. Data'First + 3) /= [79, 80, 70, 49]
        or else B (5) /= 0 or else Data'Length /= Header_Size + Word (6)
        or else (if Flag (1) then Word (6) < Search_Reference.Header_Size else Word (6) /= 0)
        or else Word (8) > 999 or else Word (10) > 2047
        or else B (20) not in 1 .. 20 or else B (21) > 3 or else B (22) > B (21)
        or else B (23) not in 1 .. 5 or else B (24) > (if B (23) = 5 then 98 else 3)
        or else B (25) > 15 or else ((B (25) and 4) /= 0 and then (B (23) < 4 or (B (25) and 8) = 0))
        or else ((B (25) and 8) /= 0 and then not Flag (8))
        or else B (26) > 3 or else B (27) > 3 or else B (28) > 3
        or else B (30) > 127 or else B (31) > 15 or else B (72) > 127
        or else B (73) > 10 or else B (74) > 4 or else B (75) mod 16 > B (75) / 16
        or else B (78) > 3 or else B (79) > 3
        or else (for some I in 80 .. Header_Size - 1 => B (I) /= 0)
      then
         return Invalid;
      end if;
      Adjustment := Word (76);
      if Adjustment >= 32_768 then Adjustment := Adjustment - 65_536; end if;
      if Adjustment not in -500 .. 500 then return Invalid; end if;
      P.Has_Search := Flag (1);
      P.Search_After_Loss := Flag (2);
      P.Lust_Tip := Flag (4);
      P.Fragment_Seen := Flag (8);
      P.Strong_Unlocked := Flag (16);
      P.Chat_Buff := Flag (32);
      P.Has_Lost_This_Run := Flag (64);
      P.Difficulty_Strong := Flag (128);
      P.Coins := Word (8);
      P.Endings_Mask := Unsigned_16 (Word (10));
      P.Total_XP := Dword (12);
      P.Win_Count := Dword (16);
      P.Player_Level := Natural (B (20));
      P.Earned_Candles := Natural (B (21));
      P.Active_Candles := Natural (B (22));
      P.Story_Stage := Natural (B (23));
      P.Round_Index := Natural (B (24));
      P.Key_Flags := B (25);
      P.Room_Visits := Natural (B (26));
      P.Earned_Cursed := Natural (B (27));
      P.Earned_Lost := Natural (B (28));
      P.Virtue_Mask := B (30);
      P.Next_Round_Buffs := B (31);
      P.Earned_Souls_Mask := Qword (32);
      P.Active_Souls_Mask := Qword (40);
      P.Pending_Rank5_Boosts := B (72);
      P.Stat_Soul_Offer_Id := B (73);
      P.Buff_Soul_Offer_Id := B (74);
      P.Search_Used_And_Cap := B (75);
      P.Max_Intox_Delta := Integer_16 (Adjustment);
      P.Location := Location_Kind'Val (B (78));
      P.Triptych_Progress := Natural (B (79));

      for D in Search_Reference.Drink_Index loop
         if (P.Virtue_Mask and Shift_Left (Unsigned_8'(1), D)) /= 0 then
            Virtues := Virtues + 1;
            if P.Stat_Soul_Offer_Id = Unsigned_8 (D + 1) then return Invalid; end if;
         end if;
         if (P.Pending_Rank5_Boosts and Shift_Left (Unsigned_8'(1), D)) /= 0
           and then ((P.Earned_Souls_Mask and Search_Reference.Unlock (D, 4)) = 0
                     or (P.Active_Souls_Mask and Search_Reference.Unlock (D)) = 0)
         then
            return Invalid;
         end if;
      end loop;
      if Virtues /= Natural (B (29))
        or else (P.Search_After_Loss and then (P.Stat_Soul_Offer_Id /= 0 or P.Buff_Soul_Offer_Id /= 0))
        or else (P.Stat_Soul_Offer_Id >= 8 and then P.Stat_Soul_Offer_Id /= B (28) + 8)
        or else Shift_Right (P.Earned_Souls_Mask or P.Active_Souls_Mask, 54) /= 0
        or else (P.Earned_Souls_Mask and Rank_V_Mask) /= 0
        or else (P.Active_Souls_Mask and Rank_V_Mask) /= 0
        or else (P.Active_Souls_Mask and not P.Earned_Souls_Mask) /= 0
        or else (Shift_Right (P.Earned_Souls_Mask, 41) and 127) /= Unsigned_64 (P.Virtue_Mask)
        or else (Shift_Right (P.Earned_Souls_Mask, 35) and 7) /= Shift_Left (Unsigned_64'(1), P.Earned_Cursed) - 1
        or else (Shift_Right (P.Earned_Souls_Mask, 38) and 7) /= Shift_Left (Unsigned_64'(1), P.Earned_Lost) - 1
      then
         return Invalid;
      end if;
      P.Earned_Virtue := Virtues;
      for Card in Card_Level_Array'Range loop
         declare
            I : constant Natural := Card_Id'Pos (Card) - 1;
            Known : constant Unsigned_8 := B (48 + I);
            Upgrade : constant Unsigned_8 := B (60 + I);
         begin
            if Known > 4 or else Upgrade > 4 or else
              (Card in Card_Demons_Liver | Card_Bad_Buzz and then (Known or Upgrade) /= 0)
            then
               return Invalid;
            end if;
            P.Trick_Ranks (Card) := Natural (Known);
            P.Soul_Trick_Ranks (Card) := Natural (Upgrade);
         end;
      end loop;
      if P.Has_Search then
         declare
            Slice renames Data (Data'First + Header_Size .. Data'Last);
         begin
            P.Search := Search_Reference.Read (Slice, Allow_Ranks => True);
            if not P.Search.Enabled or else P.Search.Coins /= P.Coins
              or else (P.Search_After_Loss and then B (Header_Size + 9) /= 0)
            then
               return Invalid;
            end if;
            for Item of P.Search.Offers loop
               if Item.Present and then Item.Rank in Search_Reference.Permanent_Rank
                 and then (P.Earned_Souls_Mask and Search_Reference.Unlock (Item.Drink, Item.Rank)) /= 0
               then
                  return Invalid;
               end if;
            end loop;
            P.Stored_Search := Search_Reference.Store (Slice);
         end;
      end if;
      P.Valid := True;
      return P;
   end Read;
end OpenReflux.Profile_Transfer;
