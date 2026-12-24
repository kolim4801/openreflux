with Interfaces;
with OpenReflux.Match;
with OpenReflux.RNG;
with OpenReflux.Seals;

package OpenReflux.Puzzles is
   Puzzle_Count : constant Positive := 24;
   subtype Puzzle_Index is Positive range 1 .. Puzzle_Count;
   subtype Title_Buf is String (1 .. 36);
   subtype Text_Buf is String (1 .. 64);

   type Hand_Spec is record
      Card : Card_Id := Card_None;
      Tier : Card_Tier := 1;
      TTL  : Natural := 0;
   end record;

   type Hand_Spec_Array is array (1 .. 4) of Hand_Spec;
   type Relic_Spec is array (1 .. 3) of Seals.Relic_Id;
   type Drink_Spec is array (1 .. 5) of Drink_Id;

   type Puzzle_Def is record
      Title                    : Title_Buf;
      Title_Len                : Natural range 0 .. Title_Buf'Length;
      Hint                     : Text_Buf;
      Hint_Len                 : Natural range 0 .. Text_Buf'Length;
      Player_Intox             : Intox_Value;
      Player_Max               : Max_Cap_Value;
      Femme_Intox              : Intox_Value;
      Femme_Max                : Max_Cap_Value;
      Coins                    : Coin_Balance := 0;
      Tray_Count               : Tray_Slot range 3 .. 5 := 3;
      Tray_Drinks              : Drink_Spec;
      Tray_Peeked_Mask         : Interfaces.Unsigned_8 := 0;
      Hand                     : Hand_Spec_Array := [others => (others => <>)];
      Hand_Count               : Natural range 0 .. 4 := 0;
      Rule1                    : Rule_Id := Rule_None;
      Rule2                    : Rule_Id := Rule_None;
      Relics                   : Relic_Spec := [others => Seals.Relic_None];
      Turn_Limit               : Positive range 1 .. 2 := 1;
      Story_Stage              : Stage_Lvl := 1;
      Double_Fist_Allowed_Hint : Boolean := False;
   end record;

   -- The String results are space-padded so callers can use fixed storage.
   function Puzzle_Title (Idx : Puzzle_Index) return Title_Buf;
   function Puzzle_Hint (Idx : Puzzle_Index) return Text_Buf;
   function Puzzle_Title_Length (Idx : Puzzle_Index) return Natural;
   function Puzzle_Hint_Length (Idx : Puzzle_Index) return Natural;
   function Puzzle_Tier (Idx : Puzzle_Index) return Positive;
   function Puzzle_Turn_Limit (Idx : Puzzle_Index) return Positive;

   procedure Load_Puzzle
     (Idx   : Puzzle_Index;
      State : out Match.Match_State;
      RNG   : in out OpenReflux.RNG.RNG_State);
end OpenReflux.Puzzles;
