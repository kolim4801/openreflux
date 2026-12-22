with Interfaces;

package OpenReflux.RNG is
   use Interfaces;

   type Stream_Kind is (Stream_Bottles, Stream_Cards, Stream_Femme_AI);
   type Stream_Words is array (Natural range 0 .. 3) of Unsigned_64;
   type Stream_State_Array is array (Stream_Kind, Natural range 0 .. 3) of Unsigned_64;
   type RNG_State is record
      Words  : Stream_State_Array;
      Seed32 : Unsigned_32;
      Mode   : Ruleset_Mode;
   end record;

   procedure Init (State : out RNG_State; Root_Seed : Unsigned_32; Mode : Ruleset_Mode);
   procedure Init (State : out RNG_State; Root_Seed : Unsigned_64; Mode : Ruleset_Mode);
   function Next_U64 (State : in out RNG_State; Stream : Stream_Kind) return Unsigned_64;
   function Next_Range (State : in out RNG_State; Stream : Stream_Kind;
                        Low, High : Integer) return Integer;
   function Next_Percent (State : in out RNG_State; Stream : Stream_Kind) return Natural;

   subtype Seed_Code_Str is String (1 .. 8);
   -- Seven Crockford digits, most significant first, followed by NUL. The
   -- leading three padding bits are zero. CRC-4/ITU (poly 3, init 0,
   -- non-reflected) covers the 30 seed/mode bits; its low two bits are stored.
   procedure Encode_Seed_Code (Seed28 : Unsigned_32; Mode : Ruleset_Mode;
                               Out_Code : out Seed_Code_Str);
   procedure Decode_Seed_Code (Code : Seed_Code_Str; Seed28 : out Unsigned_32;
                               Mode : out Ruleset_Mode; Valid : out Boolean);

   type Drink_Mask is array (Drink_Id) of Boolean;
   type Miss_Streak_Array is array (Drink_Id) of Natural range 0 .. 255;
   type Bottle_Pity_State is record
      Miss_Streak : Miss_Streak_Array := [others => 0];
   end record;
   procedure Reset_Bottle_Pity (Pity : out Bottle_Pity_State);
   -- An empty eligible mask selects Drink_None without changing pity or RNG.
   procedure Roll_Bottle_Weighted (State : in out RNG_State; Pity : in out Bottle_Pity_State;
                                   Eligible, Sin_V_Boost : Drink_Mask; Selected : out Drink_Id);
   function Paid_Change_Matches_Lineup (A1, A2, A3, B1, B2, B3 : Drink_Id) return Boolean;

   type Card_Slots is array (Natural range 0 .. 19) of Card_Id;
   type Card_Bag_State is record
      Slots : Card_Slots := [others => Card_None];
      Remaining : Natural range 0 .. 20 := 0;
   end record;
   procedure Init_Card_Bag (State : in out RNG_State; Bag : out Card_Bag_State);
   procedure Draw_Basic_Card (State : in out RNG_State; Bag : in out Card_Bag_State;
                              Card : out Card_Id);

   procedure Get_Stream_Words (State : RNG_State; Stream : Stream_Kind; Words : out Stream_Words);
   -- Reject the absorbing all-zero xoshiro state, leaving State unchanged.
   procedure Set_Stream_Words (State : in out RNG_State; Stream : Stream_Kind;
                               Words : Stream_Words; Valid : out Boolean);
   -- Byte 0 is Remaining; bytes 1..20 are Card_Id representation values.
   type Bag_Bytes is array (Natural range 0 .. 20) of Unsigned_8;
   procedure Get_Bag_Bytes (Bag : Card_Bag_State; Bytes : out Bag_Bytes);
   -- Reject malformed snapshots, leaving Bag unchanged.
   procedure Set_Bag_Bytes (Bag : in out Card_Bag_State; Bytes : Bag_Bytes; Valid : out Boolean);
end OpenReflux.RNG;
