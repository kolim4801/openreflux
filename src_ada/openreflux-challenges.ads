with Interfaces;
with OpenReflux.Match;
with OpenReflux.Save;
with OpenReflux.Seals;

package OpenReflux.Challenges is
   use Interfaces;

   Mut_Dual_Rules      : constant Unsigned_16 := 1;
   Mut_All_Strong      : constant Unsigned_16 := 2;
   Mut_Glass_Cannon    : constant Unsigned_16 := 4;
   Mut_No_Peeks        : constant Unsigned_16 := 8;
   Mut_High_Roller     : constant Unsigned_16 := 16;
   Mut_Volatile_Tray   : constant Unsigned_16 := 32;
   Mut_Chaos_Deck      : constant Unsigned_16 := 64;
   Mut_Sudden_Overkill : constant Unsigned_16 := 128;
   Mutator_Count_Max  : constant := 8;

   procedure Derive_Daily
     (Ymd      : Unsigned_32;
      Seed     : out Unsigned_64;
      Mutators : out Unsigned_16;
      AI       : out Unsigned_8;
      Relic    : out Seals.Relic_Id);

   subtype Receipt_Str is String (1 .. 11);

   function Count_Mutators (Mask : Unsigned_16) return Natural;
   procedure Compute_Score_And_Grade
     (Wins, Overkills, Coins, Candles, Turns, Ascension, Mut_Count : Natural;
      Score : out Unsigned_16;
      Grade : out Unsigned_8);
   procedure Format_Receipt
     (Ymd : Unsigned_32; Score : Unsigned_16; Grade : Unsigned_8;
      Out_Code : out Receipt_Str);

   function Compact_Ymd (Ymd : Unsigned_32) return Unsigned_16;
   procedure Record_Hall_Of_Fame
     (State : in out Save.Save_State; Score : Unsigned_16;
      Meta, Rounds : Unsigned_8; Ymd : Unsigned_32);

   procedure Apply_Run_Modifiers
     (Cfg : in out Match.Match_Config; Ascension : Unsigned_8;
      Mutators : Unsigned_16);

   Trophy_First_Win      : constant Unsigned_16 := 2 ** 0;
   Trophy_Overkill       : constant Unsigned_16 := 2 ** 1;
   Trophy_Black_Bunny    : constant Unsigned_16 := 2 ** 2;
   Trophy_Bar_Soul       : constant Unsigned_16 := 2 ** 3;
   Trophy_Key_Bearer     : constant Unsigned_16 := 2 ** 4;
   Trophy_Relic_Hunter   : constant Unsigned_16 := 2 ** 5;
   Trophy_Shop_Spender   : constant Unsigned_16 := 2 ** 6;
   Trophy_Puzzle_Apprent : constant Unsigned_16 := 2 ** 7;
   Trophy_Puzzle_Master  : constant Unsigned_16 := 2 ** 8;
   Trophy_Daily_Finisher : constant Unsigned_16 := 2 ** 9;
   Trophy_Ascended       : constant Unsigned_16 := 2 ** 10;
   Trophy_Endless_Ten    : constant Unsigned_16 := 2 ** 11;
   Trophy_Boss_Femme     : constant Unsigned_16 := 2 ** 12;
   Trophy_Mind_Reader    : constant Unsigned_16 := 2 ** 13;
   Trophy_True_Goddess   : constant Unsigned_16 := 2 ** 14;
   Trophy_Collector      : constant Unsigned_16 := 2 ** 15;

   procedure Evaluate_Trophies (State : in out Save.Save_State);
   function Unlocked_Shader_Mask (Trophies : Unsigned_16) return Unsigned_8;
end OpenReflux.Challenges;
