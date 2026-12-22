with Interfaces;
with OpenReflux.Bar3D;

package OpenReflux.Search_Reference is
   use Interfaces;

   type Bytes is array (Natural range <>) of Unsigned_8 with Component_Size => 8;
   Header_Size : constant := 20;
   Offer_Size : constant := 52;
   Max_Offers : constant := 3;
   Max_File_Size : constant := Header_Size + Max_Offers * Offer_Size;
   -- The saved record leaves the SRO1 signature and initial balance out of the run snapshot.
   Stored_Size : constant := Max_File_Size - 6;
   subtype Stored_Reference is Bytes (0 .. Stored_Size - 1);
   Empty_Stored : constant Stored_Reference := [others => 0];
   subtype Spot is Natural range 0 .. Max_Offers;
   subtype Drink_Index is Natural range 0 .. 6;
   subtype Soul_Rank is Positive range 1 .. 5;
   subtype Permanent_Rank is Soul_Rank range 1 .. 4;
   Boost_Rank : constant Soul_Rank := 5;
   type Vector is array (0 .. 2) of Float;
   type Axes is array (0 .. 2) of Vector;
   type Offer is record
      Present : Boolean := False;
      Drink : Drink_Index := 0;
      Rank : Soul_Rank := 1;
      Upgrade : Card_Id := Card_None;
      Price : Coin_Balance := 0;
      Center : Vector := [others => 0.0];
      Directions : Axes := [others => [others => 0.0]];
      Extents : Vector := [others => 0.0];
   end record;
   type Offers_By_Spot is array (Spot range 1 .. Max_Offers) of Offer;
   type Reference is record
      Enabled : Boolean := False;
      Coins : Coin_Balance := 0;
      Alcohol : Intox_Value := 0;
      Acquired : Unsigned_64 := 0;
      Reach, Radius : Float := 0.0;
      Offers : Offers_By_Spot;
   end record;

   function Unlock (Drink : Drink_Index; Rank : Soul_Rank := 1) return Unsigned_64;
   function Read (Data : Bytes; Allow_Ranks : Boolean := False) return Reference;
   function Store (Data : Bytes) return Stored_Reference
     with Pre => Data'Length in Header_Size .. Max_File_Size;
   function Read_Stored (Data : Stored_Reference) return Reference;
   function Save_Version (Data : Stored_Reference) return Unsigned_8;
   function Pending_Boosts (Data : Stored_Reference) return Unsigned_8;
   procedure Queue_Boost (Data : in out Stored_Reference; Drink : Drink_Index);
   function Taken (Data : Stored_Reference; Acquired : Unsigned_64) return Unsigned_64;
   function Available (State : Reference; Acquired : Unsigned_64) return Unsigned_8;
   function Focus (State : Reference; Camera : Bar3D.Bar3D_State; Eye_Height : Float;
                   Acquired : Unsigned_64) return Spot;
end OpenReflux.Search_Reference;
