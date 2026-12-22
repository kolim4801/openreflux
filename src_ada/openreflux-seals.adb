package body OpenReflux.Seals is
   use type Interfaces.Unsigned_8;

   function Bit (Index : Natural) return Interfaces.Unsigned_8 is
     (Interfaces.Shift_Left (Interfaces.Unsigned_8'(1), Index));

   function Is_Seal_Active (Seals : Seal_Mask; Seal : Seal_Id) return Boolean is
     ((Seals and Bit (Seal - 1)) /= 0);
   function Effective_Danger_Offset (Seals : Seal_Mask) return Natural is
     (if Is_Seal_Active (Seals, Luxuria) then 6 else 4);
   function Round_Stage_Is_Compound_Boss
     (Round : Positive; Seals : Seal_Mask) return Boolean is
     (Is_Seal_Active (Seals, Ira) and then Round mod 3 = 0);
   function Change_Cost_Surcharge (Seals : Seal_Mask) return Natural is
     (if Is_Seal_Active (Seals, Avaritia) then 15 else 0);
   function Overkill_Reward_Multiplier (Seals : Seal_Mask) return Positive is
     (if Is_Seal_Active (Seals, Avaritia) then 2 else 1);
   function Femme_Gauge_Bonus_Percent (Seals : Seal_Mask) return Natural is
     (if Is_Seal_Active (Seals, Luxuria) then 15 else 0);
   function Mirror_Check_Available
     (Seals : Seal_Mask; Intoxication, Max : Intox_Value;
      Already_Used : Boolean) return Boolean is
     (Is_Seal_Active (Seals, Invidia) and then not Already_Used
      and then Intoxication * 5 > Max * 3);
   function Finale_Last_Call (Round : Positive; Seals : Seal_Mask) return Boolean is
     (Round = 12 and then Is_Seal_Active (Seals, Gula));
   function Gauntlet_Round_Cap
     (Round : Positive; Difficulty : Difficulty_Mode; Seals : Seal_Mask)
      return Max_Cap_Value
   is
      Caps : constant array (1 .. 12) of Max_Cap_Value :=
        [6, 12, 18, 36, 42, 48, 66, 72, 78, 108, 138, 168];
      Index : constant Positive := Positive'Min (Round, 12);
      Base : constant Max_Cap_Value := Caps (Index);
   begin
      if Difficulty = Diff_Strong or else Is_Seal_Active (Seals, Gula) then
         return Base * 3 / 2;
      end if;
      return Base;
   end Gauntlet_Round_Cap;

   procedure Evaluate_Tray_Adjacency
     (Drinks : Tray_Drink_Array; ABVs : Tray_ABV_Array; Count : Tray_Slot;
      Extended_Active : Boolean; State : in out Tray_Chemistry_State) is
   begin
      State.Volatile_Adjacent_Mask := 0;
      if Extended_Active then
         for S in 1 .. Count - 1 loop
            if Drinks (S) /= Drink_Water and then Drinks (S + 1) /= Drink_Water
              and then Drinks (S) /= Drink_None and then Drinks (S + 1) /= Drink_None
              and then abs (ABVs (S) - ABVs (S + 1)) >= 4
            then
               State.Volatile_Adjacent_Mask := State.Volatile_Adjacent_Mask or Bit (S - 1);
            end if;
         end loop;
      end if;
   end Evaluate_Tray_Adjacency;

   procedure On_Slot_Consumed
     (Slot : Tray_Slot; Drinks : Tray_Drink_Array;
      ABVs : in out Tray_ABV_Array; Count : Tray_Slot;
      Extended_Active, Has_Demons_Liver : Boolean;
      State : in out Tray_Chemistry_State;
      Siphon_Coins_Out, Splash_To_Opponent_Out : out Natural)
   is
      Base : constant ABV_Value := ABVs (Slot);
   begin
      Siphon_Coins_Out := 0;
      Splash_To_Opponent_Out := 0;
      if Slot > Count then
         return;
      end if;
      if Base > 0 then
         ABVs (Slot) := ABV_Value'Min (ABV_Value'Last,
           Base + 2 * State.Ferment_Stacks (Slot));
      end if;
      State.Ferment_Stacks (Slot) := 0;
      if Extended_Active then
         for S in 1 .. Count - 1 loop
            if (S = Slot or else S + 1 = Slot)
              and then (State.Volatile_Adjacent_Mask and Bit (S - 1)) /= 0
            then
               declare
                  Neighbor : constant Tray_Slot := (if S = Slot then S + 1 else S);
               begin
                  if Base <= 1 and then ABVs (Neighbor) >= 5 then
                     ABVs (Neighbor) := ABVs (Neighbor) - 1;
                     Siphon_Coins_Out := Siphon_Coins_Out + 10;
                  elsif Base >= 5 and then not Has_Demons_Liver then
                     Splash_To_Opponent_Out := Splash_To_Opponent_Out + 2;
                  end if;
               end;
            end if;
         end loop;
      end if;
      Evaluate_Tray_Adjacency (Drinks, ABVs, Count, Extended_Active, State);
   end On_Slot_Consumed;

   procedure On_Turn_End_Ferment
     (Consumed_Mask : Interfaces.Unsigned_8; Count : Tray_Slot;
      Turn_Num : Positive; Seals : Interfaces.Unsigned_8;
      Extended_Active : Boolean; State : in out Tray_Chemistry_State) is
   begin
      if Extended_Active then
         for S in 1 .. Count loop
            if (Consumed_Mask and Bit (S - 1)) = 0 then
               State.Ferment_Stacks (S) := Ferment_Stack'Min (3, State.Ferment_Stacks (S) + 1);
               if S = 2 and then Turn_Num mod 2 = 1 and then Is_Seal_Active (Seals, Acedia) then
                  State.Ferment_Stacks (S) := Ferment_Stack'Min (3, State.Ferment_Stacks (S) + 1);
               end if;
            end if;
         end loop;
      end if;
   end On_Turn_End_Ferment;

   function Has_Relic (State : Relic_State; Relic : Relic_Id) return Boolean is
   begin
      if Relic = Relic_None then
         return False;
      end if;
      for Item of State.Held loop
         if Item = Relic then
            return True;
         end if;
      end loop;
      return False;
   end Has_Relic;
   function Kiss_Bonus_ABV (State : Relic_State; Bad_Buzz_Stacks : Natural) return Natural is
     (if Has_Relic (State, Alchemists_Coaster) then Natural'Min (Bad_Buzz_Stacks, Natural'Last / 3) * 3 else 0);
   function Cool_Off_Refund (State : Relic_State; Max_Lost : Natural) return Natural is
     (if Has_Relic (State, Stygian_Ice_Pick) then Natural'Min (Max_Lost, Natural'Last / 20) * 20 else 0);
   function Demons_Liver_Turns (State : Relic_State) return Positive is
     (if Has_Relic (State, Broken_Hourglass) then 3 else 2);
   function Gilded_Overkill_Bonus (State : Relic_State) return Natural is
     (if Has_Relic (State, Gilded_Measure) then 5 else 0);
   function Chalice_Reflection_Bonus (State : Relic_State) return Natural is
     (if Has_Relic (State, Echoing_Chalice) then 1 else 0);
   function Stopper_Splash_Reduction (State : Relic_State) return Natural is
     (if Has_Relic (State, Ember_Stopper) then 1 else 0);
end OpenReflux.Seals;
