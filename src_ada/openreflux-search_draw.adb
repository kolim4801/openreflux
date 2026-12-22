with OpenReflux.RNG;

package body OpenReflux.Search_Draw is
   subtype U8 is Unsigned_8;
   subtype Reference_File is Bytes (0 .. Max_File_Size - 1);

   function Start_Reference (Table : Catalog) return Reference_File is
      Raw : Reference_File := [others => 0];
   begin
      Raw (0 .. 3) := [83, 82, 79, 49];  -- SRO1
      Raw (12 .. 19) := Table.Targeting;
      return Raw;
   end Start_Reference;

   function Read (Data : Bytes) return Catalog is
      Table : Catalog;
      Count : Natural;
      Next : Natural := Catalog_Header + Max_Offers * Offer_Size;
      Max_Rank : Soul_Rank;
      Tip_Conditions : Boolean;
      function Byte (Offset : Natural) return U8 is (Data (Data'First + Offset));
      function Word (Offset : Natural) return Natural is
        (Natural (Byte (Offset)) + 256 * Natural (Byte (Offset + 1)));
   begin
      if Data'Length not in Minimum_Size .. Maximum_Size or else
        Data (Data'First .. Data'First + 2) /= [83, 68, 82]  -- SDR
        or else Byte (3) not in 49 .. 52
        or else Byte (4) /= Max_Offers or else Byte (6) not in 1 .. 16 or else Byte (7) /= 0
      then
         return Table;
      end if;
      Max_Rank := (case Byte (3) is when 51 .. 52 => 5, when 50 => 4, when others => 1);
      Tip_Conditions := Byte (3) = 52;
      Count := Natural (Byte (5));
      if Count < Max_Offers or else Count > (Drink_Index'Last + 1) * Max_Rank
        or else Data'Length /= Next + Count * Candidate_Size
      then
         return Table;
      end if;
      Table.Targeting := Data (Data'First + 8 .. Data'First + 15);
      Table.Targets := Data (Data'First + Catalog_Header .. Data'First + Next - 1);
      declare
         Raw : Reference_File := Start_Reference (Table);
      begin
         Raw (9) := Max_Offers;
         Raw (Header_Size .. Raw'Last) := Table.Targets;
         for I in 0 .. Max_Offers - 1 loop
            declare
               Offset : constant Natural := Header_Size + I * Offer_Size;
            begin
               if Raw (Offset .. Offset + 3) /= [U8 (I + 1), 0, 0, 0] then return (others => <>); end if;
               Raw (Offset + 1) := U8 (I);
            end;
         end loop;
         if not Search_Reference.Read (Raw).Enabled then return (others => <>); end if;
      end;
      for Row in 1 .. Count loop
         declare
            Code : constant Natural := Natural (Byte (Next));
            Drink : constant Natural := Code mod 8;
            Rank : constant Natural := 1 + Code / 8;
            Minimum : constant Natural := Natural (Byte (Next + 1));
            Weight : constant Natural := Word (Next + 2);
            Cost : constant Natural := Word (Next + 4);
            Upgrade : constant Natural := Cost / 1024;
            Tip : constant Natural := Word (Next + 6);
         begin
            if Drink not in Drink_Index or else Rank not in Soul_Rank or else Minimum > 7
              or else Cost mod 1024 not in Coin_Balance or else Rank > Max_Rank
              or else (if Rank = Boost_Rank then Weight /= 0 or else Minimum /= 0 else Weight not in 1 .. 1000)
              or else (if Rank in 1 | Boost_Rank then Upgrade /= 0
                       else Upgrade not in 1 .. Card_Id'Pos (Card_Id'Last)
                         or else Card_Id'Val (Upgrade) in Card_Demons_Liver | Card_Bad_Buzz)
              or else Tip /= (if Tip_Conditions and then Drink = 2 then 1 else 0)
              or else Table.Rows (Code).Present
            then
               return (others => <>);
            end if;
            Table.Rows (Code) := (True, Weight, Cost, Minimum, Tip = 1);
            Next := Next + Candidate_Size;
         end;
      end loop;
      Table.Limit := Natural'Min (Max_Offers, Natural (Byte (6)));
      return Table;
   end Read;

   function Roll (Table : Catalog; Seed, Acquired, Active : Unsigned_64;
                 Alcohol : Intox_Value; Lust_Tip : Boolean)
                  return Stored_Reference is
      type Weights is array (Offer_Code) of Natural;
      Eligible : Weights := [others => 0];
      First_Common : constant Offer_Code := (Boost_Rank - 1) * 8;
      Next_Rank : array (Drink_Index) of Soul_Rank := [others => 1];
      R : RNG.RNG_State;
      Raw : Reference_File := Start_Reference (Table);
      Drinks, Total, Common, Count : Natural := 0;
   begin
      if Table.Limit = 0 then return Empty_Stored; end if;
      Raw (6) := U8 (Alcohol mod 256);
      Raw (7) := U8 (Alcohol / 256);
      for Drink in Drink_Index loop
         if (Acquired and Unlock (Drink)) /= 0 then
            Drinks := Drinks + 1;
            Raw (8) := Raw (8) or Shift_Left (U8'(1), Drink);
         end if;
         for Rank in Permanent_Rank loop
            exit when (Acquired and Unlock (Drink, Rank)) = 0;
            Next_Rank (Drink) := Rank + 1;
         end loop;
      end loop;
      for Code in Offer_Code loop
         if Table.Rows (Code).Present then
            declare
               Drink : constant Drink_Index := Code mod 8;
               Rank : constant Soul_Rank := 1 + Code / 8;
            begin
               if Drinks >= Table.Rows (Code).Minimum_Drinks and then Rank = Next_Rank (Drink)
                 and then (not Table.Rows (Code).Needs_Lust_Tip or else Lust_Tip)
                 and then (Rank /= Boost_Rank or else (Active and Unlock (Drink)) /= 0)
               then
                  if Rank = Boost_Rank then
                     Eligible (Code) := 1;
                     Common := Common + 1;
                  else
                     Eligible (Code) := Table.Rows (Code).Weight;
                     Total := Total + Eligible (Code);
                  end if;
               end if;
            end;
         end if;
      end loop;
      RNG.Init (R, Seed, Reflux_Extended);
      for Slot in 0 .. Table.Limit - 1 loop
         exit when Total = 0 and Common = 0;
         declare
            -- Common rewards have no saved weight. Use them to fill vacant native offer slots.
            Use_Common : constant Boolean := Total = 0;
            First : constant Offer_Code := (if Use_Common then First_Common else 0);
            Last : constant Offer_Code := (if Use_Common then Offer_Code'Last else First_Common - 1);
            Draw : Natural := RNG.Next_Range (R, RNG.Stream_Bottles, 0, (if Use_Common then Common else Total) - 1);
            Target : constant Natural := Slot * Offer_Size;
            Dest : constant Natural := Header_Size + Target;
         begin
            for Code in First .. Last loop
               if Draw < Eligible (Code) then
                  Raw (Dest .. Dest + Offer_Size - 1) := Table.Targets (Target .. Target + Offer_Size - 1);
                  Raw (Dest + 1) := U8 (Code);
                  if Use_Common then Raw (3) := 51;
                  elsif Code >= 8 then Raw (3) := 50;
                  end if;
                  Raw (Dest + 2) := U8 (Table.Rows (Code).Packed_Price mod 256);
                  Raw (Dest + 3) := U8 (Table.Rows (Code).Packed_Price / 256);
                  if Use_Common then Common := Common - 1;
                  else Total := Total - Eligible (Code);
                  end if;
                  Eligible (Code) := 0;
                  Count := Count + 1;
                  exit;
               end if;
               Draw := Draw - Eligible (Code);
            end loop;
         end;
      end loop;
      Raw (9) := U8 (Count);
      return Store (Raw (0 .. Header_Size + Count * Offer_Size - 1));
   end Roll;
end OpenReflux.Search_Draw;
