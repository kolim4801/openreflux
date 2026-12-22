with Interfaces;
with OpenReflux.Search_Reference;

package OpenReflux.Search_Draw is
   use Interfaces;
   use OpenReflux.Search_Reference;

   Catalog_Header : constant := 16;
   Candidate_Size : constant := 8;
   Minimum_Size : constant := Catalog_Header + Max_Offers * (Offer_Size + Candidate_Size);
   Maximum_Size : constant := Catalog_Header + Max_Offers * Offer_Size +
     (Drink_Index'Last + 1) * Soul_Rank'Last * Candidate_Size;

   type Catalog is private;
   function Read (Data : Bytes) return Catalog;
   function Roll (Table : Catalog; Seed, Acquired, Active : Unsigned_64;
                 Alcohol : Intox_Value; Lust_Tip : Boolean)
                  return Stored_Reference;

private
   type Candidate is record
      Present : Boolean := False;
      Weight : Natural range 0 .. 1000 := 0;
      Packed_Price : Natural range 0 .. 13 * 1024 - 1 := 0;
      Minimum_Drinks : Natural range 0 .. 7 := 0;
      Needs_Lust_Tip : Boolean := False;
   end record;
   subtype Offer_Code is Natural range 0 .. 39;
   type Candidates is array (Offer_Code) of Candidate;
   type Catalog is record
      Limit : Spot := 0;
      Targeting : Bytes (0 .. 7) := [others => 0];
      Targets : Bytes (0 .. Max_Offers * Offer_Size - 1) := [others => 0];
      Rows : Candidates;
   end record;
end OpenReflux.Search_Draw;
