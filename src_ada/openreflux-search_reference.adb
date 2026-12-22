with Ada.Numerics.Elementary_Functions;
with Ada.Unchecked_Conversion;

package body OpenReflux.Search_Reference is
   use Ada.Numerics.Elementary_Functions;
   subtype U8 is Unsigned_8;
   subtype U32 is Unsigned_32;
   Magic : constant Bytes (0 .. 2) := [83, 82, 79];  -- SRO
   -- Bytes 10 and 11 of the file header are reserved. Snapshots reuse them.
   Stored_Boosts : constant := 4;
   Stored_Marker : constant := 5;

   function Unlock (Drink : Drink_Index; Rank : Soul_Rank := 1) return Unsigned_64 is
     (Shift_Left (Unsigned_64'(1), Drink * 5 + Rank - 1));

   function Dot (A, B : Vector) return Float is
     (A (0) * B (0) + A (1) * B (1) + A (2) * B (2));

   function To_Float is new Ada.Unchecked_Conversion (U32, Float);

   function Read (Data : Bytes; Allow_Ranks : Boolean := False) return Reference is
      State : Reference;
      subtype Coordinate is Float range -16.0 .. 16.0;
      Offered : Unsigned_64 := 0;
      Max_Rank : Soul_Rank;

      function Byte (Offset : Natural) return U8 is (Data (Data'First + Offset));
      function Word (Offset : Natural) return Natural is
        (Natural (Byte (Offset)) + 256 * Natural (Byte (Offset + 1)));
      function Real (Offset : Natural) return Float is
        (To_Float (U32 (Word (Offset)) or Shift_Left (U32 (Word (Offset + 2)), 16)));
   begin
      if Data'Length not in Header_Size .. Max_File_Size
        or else Data (Data'First .. Data'First + 2) /= Magic
        or else (Byte (3) /= 49 and then (not Allow_Ranks or else Byte (3) not in 50 .. 51))
        or else Natural (Byte (9)) > Max_Offers or else
          Data'Length /= Header_Size + Natural (Byte (9)) * Offer_Size
        or else Word (4) > Coin_Balance'Last or else Word (6) > Intox_Value'Last
        or else Byte (8) > 127 or else Word (10) /= 0
      then
         return State;
      end if;
      Max_Rank := (case Byte (3) is when 51 => 5, when 50 => 4, when others => 1);
      State.Coins := Word (4);
      State.Alcohol := Word (6);
      State.Reach := Real (12);
      State.Radius := Real (16);
      if not (State.Reach in 0.25 .. 3.0 and State.Radius in 0.005 .. 0.15) then
         return (others => <>);
      end if;
      for Drink in Drink_Index loop
         if (Byte (8) and Shift_Left (U8'(1), Drink)) /= 0 then
            State.Acquired := State.Acquired or Unlock (Drink);
         end if;
      end loop;
      for Row in 1 .. Natural (Byte (9)) loop
         declare
            Start : constant Natural := Header_Size + (Row - 1) * Offer_Size;
            Id : constant Natural := Natural (Byte (Start));
            Code : constant Natural := Natural (Byte (Start + 1));
            Drink : constant Natural := Code mod 8;
            Rank : constant Natural := 1 + Code / 8;
            Cost : constant Natural := Word (Start + 2);
            Price : constant Natural := Cost mod 1024;
            Upgrade : constant Natural := Cost / 1024;
         begin
            if Id not in State.Offers'Range or else Drink not in Drink_Index or else Rank not in Soul_Rank
              or else Price > Coin_Balance'Last or else State.Offers (Id).Present
              or else Rank > Max_Rank
              or else (if Rank in 1 | Boost_Rank then Upgrade /= 0
                       else Upgrade not in 1 .. Card_Id'Pos (Card_Id'Last)
                         or else Card_Id'Val (Upgrade) in Card_Demons_Liver | Card_Bad_Buzz)
              or else ((State.Acquired or Offered) and Unlock (Drink, Rank)) /= 0
            then
               return (others => <>);
            end if;
            declare
               Item renames State.Offers (Id);
            begin
               Item.Present := True;
               Item.Drink := Drink;
               Item.Rank := Rank;
               Item.Upgrade := Card_Id'Val (Upgrade);
               Item.Price := Price;
               for I in Vector'Range loop
                  Item.Center (I) := Real (Start + 4 + 4 * I);
                  if Item.Center (I) not in Coordinate then return (others => <>); end if;
                  for J in Vector'Range loop
                     Item.Directions (I) (J) := Real (Start + 16 + 12 * I + 4 * J);
                     if Item.Directions (I) (J) not in Coordinate then return (others => <>); end if;
                  end loop;
                  Item.Extents (I) := Sqrt (Dot (Item.Directions (I), Item.Directions (I)));
                  if Item.Extents (I) not in 0.01 .. 5.0 then return (others => <>); end if;
                  for Value of Item.Directions (I) loop Value := Value / Item.Extents (I); end loop;
                  for J in 0 .. I - 1 loop
                     if abs Dot (Item.Directions (I), Item.Directions (J)) > 0.02 then
                        return (others => <>);
                     end if;
                  end loop;
               end loop;
            end;
            Offered := Offered or Unlock (Drink, Rank);
         end;
      end loop;
      State.Enabled := True;
      return State;
   end Read;

   function Store (Data : Bytes) return Stored_Reference is
      Result : Stored_Reference := Empty_Stored;
   begin
      Result (0 .. Data'Length - 7) := Data (Data'First + 6 .. Data'Last);
      Result (Stored_Marker) := Data (Data'First + 3) - 48;
      return Result;
   end Store;

   function Read_Stored (Data : Stored_Reference) return Reference is
      Count : constant Natural := Natural (Data (3));
   begin
      if Data (Stored_Marker) not in 1 .. 3 or else Count > Max_Offers
        or else Data (Stored_Boosts) > 127
        or else (Data (Stored_Marker) < 3 and then Data (Stored_Boosts) /= 0)
      then
         return (others => <>);
      end if;
      declare
         Raw : Bytes (0 .. Header_Size + Count * Offer_Size - 1);
      begin
         Raw (0 .. 2) := Magic;
         Raw (3) := 48 + Data (Stored_Marker);
         Raw (4 .. 5) := [0, 0];
         Raw (6 .. Raw'Last) := Data (0 .. Raw'Last - 6);
         Raw (10 .. 11) := [0, 0];
         declare
            State : constant Reference := Read (Raw, Allow_Ranks => True);
            Offered : U8 := 0;
         begin
            for Item of State.Offers loop
               if Item.Present and then Item.Rank = Boost_Rank then
                  Offered := Offered or Shift_Left (U8'(1), Item.Drink);
               end if;
            end loop;
            if (Data (Stored_Boosts) and not Offered) /= 0 then return (others => <>); end if;
            return State;
         end;
      end;
   end Read_Stored;

   function Save_Version (Data : Stored_Reference) return U8 is
     (U8'Max (1, Data (Stored_Marker)));

   function Pending_Boosts (Data : Stored_Reference) return U8 is
     (if Data (Stored_Marker) = 3 then Data (Stored_Boosts) else 0);

   procedure Queue_Boost (Data : in out Stored_Reference; Drink : Drink_Index) is
   begin
      Data (Stored_Boosts) := Pending_Boosts (Data) or Shift_Left (U8'(1), Drink);
   end Queue_Boost;

   function Taken (Data : Stored_Reference; Acquired : Unsigned_64) return Unsigned_64 is
      Result : Unsigned_64 := Acquired;
      Boosts : constant U8 := Pending_Boosts (Data);
   begin
      for Drink in Drink_Index loop
         if (Boosts and Shift_Left (U8'(1), Drink)) /= 0 then
            Result := Result or Unlock (Drink, Boost_Rank);
         end if;
      end loop;
      return Result;
   end Taken;

   function Available (State : Reference; Acquired : Unsigned_64) return U8 is
      Mask : U8 := 0;
   begin
      for Id in State.Offers'Range loop
         if State.Offers (Id).Present and then (Acquired and Unlock (State.Offers (Id).Drink, State.Offers (Id).Rank)) = 0 then
            Mask := Mask or Shift_Left (U8'(1), Id - 1);
         end if;
      end loop;
      return Mask;
   end Available;

   -- Intersect the view segment with the recorded oriented box expanded by the targeting radius.
   function Hit (Item : Offer; Origin, Direction : Vector; Radius : Float; Depth : in out Float)
     return Boolean is
      Near : Float := 0.0;
      Far : Float := Depth;
      Relative : Vector;
   begin
      for I in Vector'Range loop Relative (I) := Origin (I) - Item.Center (I); end loop;
      for I in Vector'Range loop
         declare
            Position : constant Float := Dot (Relative, Item.Directions (I));
            Ray : constant Float := Dot (Direction, Item.Directions (I));
            Extent : constant Float := Item.Extents (I) + Radius;
            First, Last : Float;
         begin
            if abs Ray < 0.00001 then
               if abs Position > Extent then return False; end if;
            else
               First := (-Extent - Position) / Ray;
               Last := (Extent - Position) / Ray;
               Near := Float'Max (Near, Float'Min (First, Last));
               Far := Float'Min (Far, Float'Max (First, Last));
               if Near > Far then return False; end if;
            end if;
         end;
      end loop;
      Depth := Near;
      return True;
   end Hit;

   function Focus (State : Reference; Camera : Bar3D.Bar3D_State; Eye_Height : Float;
                   Acquired : Unsigned_64) return Spot is
      Pitch : constant Float := Camera.Pitch_Rad;
      Yaw : constant Float := Camera.Yaw_Rad;
      Origin : constant Vector := [Camera.Pos_X, Camera.Pos_Y + Eye_Height, Camera.Pos_Z];
      Direction : constant Vector := [-Sin (Yaw) * Cos (Pitch), Sin (Pitch), -Cos (Yaw) * Cos (Pitch)];
      Mask : constant U8 := Available (State, Acquired);
      Nearest : Float := State.Reach;
      Result : Spot := 0;
   begin
      for Id in State.Offers'Range loop
         if (Mask and Shift_Left (U8'(1), Id - 1)) /= 0 and then
           Hit (State.Offers (Id), Origin, Direction, State.Radius, Nearest)
         then
            Result := Id;
         end if;
      end loop;
      return Result;
   end Focus;
end OpenReflux.Search_Reference;
