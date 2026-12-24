with Interfaces;

package OpenReflux.Seals is
   subtype Seal_Mask is Interfaces.Unsigned_8;
   subtype Seal_Id is Integer range 1 .. 7;
   Superbia : constant Seal_Id := 1;
   Acedia   : constant Seal_Id := 2;
   Luxuria  : constant Seal_Id := 3;
   Ira      : constant Seal_Id := 4;
   Avaritia : constant Seal_Id := 5;
   Invidia  : constant Seal_Id := 6;
   Gula     : constant Seal_Id := 7;

   function Is_Seal_Active (Seals : Seal_Mask; Seal : Seal_Id) return Boolean;
   function Effective_Danger_Offset (Seals : Seal_Mask) return Natural;
   function Round_Stage_Is_Compound_Boss
     (Round : Positive; Seals : Seal_Mask) return Boolean;
   function Change_Cost_Surcharge (Seals : Seal_Mask) return Natural;
   function Overkill_Reward_Multiplier (Seals : Seal_Mask) return Positive;
   function Femme_Gauge_Bonus_Percent (Seals : Seal_Mask) return Natural;
   function Mirror_Check_Available
     (Seals : Seal_Mask; Intoxication, Max : Intox_Value;
      Already_Used : Boolean) return Boolean;
   function Finale_Last_Call (Round : Positive; Seals : Seal_Mask) return Boolean;
   function Gauntlet_Round_Cap
     (Round : Positive; Difficulty : Difficulty_Mode; Seals : Seal_Mask)
      return Max_Cap_Value;

   type Tray_Drink_Array is array (Tray_Slot) of Drink_Id;
   type Tray_ABV_Array is array (Tray_Slot) of ABV_Value;
   subtype Ferment_Stack is Natural range 0 .. 3;
   type Ferment_Stack_Array is array (Tray_Slot) of Ferment_Stack;
   type Tray_Chemistry_State is record
      Volatile_Adjacent_Mask : Interfaces.Unsigned_8 := 0;
      Ferment_Stacks : Ferment_Stack_Array := [others => 0];
   end record;
   procedure Evaluate_Tray_Adjacency
     (Drinks : Tray_Drink_Array; ABVs : Tray_ABV_Array; Count : Tray_Slot;
      Extended_Active : Boolean; State : in out Tray_Chemistry_State);
   procedure On_Slot_Consumed
     (Slot : Tray_Slot; Drinks : Tray_Drink_Array;
      ABVs : in out Tray_ABV_Array; Count : Tray_Slot;
      Extended_Active, Has_Demons_Liver : Boolean;
      State : in out Tray_Chemistry_State;
      Siphon_Coins_Out, Splash_To_Opponent_Out : out Natural);
   procedure On_Turn_End_Ferment
     (Consumed_Mask : Interfaces.Unsigned_8; Count : Tray_Slot;
      Turn_Num : Positive; Seals : Interfaces.Unsigned_8;
      Extended_Active : Boolean; State : in out Tray_Chemistry_State);

   type Relic_Id is (Relic_None, Alchemists_Coaster, Stygian_Ice_Pick,
                     Broken_Hourglass, Gilded_Measure, Echoing_Chalice,
                     Ember_Stopper, Iron_Stomach, Bartenders_Ear);
   for Relic_Id use (Relic_None => 0, Alchemists_Coaster => 1,
                     Stygian_Ice_Pick => 2, Broken_Hourglass => 3,
                     Gilded_Measure => 4, Echoing_Chalice => 5,
                     Ember_Stopper => 6, Iron_Stomach => 7, Bartenders_Ear => 8);
   type Held_Relics is array (1 .. 3) of Relic_Id;
   type Relic_State is record
      Held : Held_Relics := [others => Relic_None];
   end record;
   function Has_Relic (State : Relic_State; Relic : Relic_Id) return Boolean;
   function Kiss_Bonus_ABV (State : Relic_State; Bad_Buzz_Stacks : Natural)
      return Natural;
   function Cool_Off_Refund (State : Relic_State; Max_Lost : Natural)
      return Natural;
   function Demons_Liver_Turns (State : Relic_State) return Positive;
   -- Optional clean-room effects: +5 coins per overkill, +1 reflected ABV,
   -- and one point less splashback respectively.
   function Gilded_Overkill_Bonus (State : Relic_State) return Natural;
   function Chalice_Reflection_Bonus (State : Relic_State) return Natural;
   function Stopper_Splash_Reduction (State : Relic_State) return Natural;
end OpenReflux.Seals;
