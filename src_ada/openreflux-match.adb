package body OpenReflux.Match is
   --  Debug checks deliberately trap locally under No_Exception_Propagation.
   pragma Warnings (Off, "-gnatw.x");
   package Random renames OpenReflux.RNG;
   use OpenReflux.Seals;
   use type Interfaces.Unsigned_8, Interfaces.Unsigned_16, Interfaces.Unsigned_32;

   subtype U8 is Interfaces.Unsigned_8;
   subtype Play_Tier is Card_Tier range 1 .. 4;

   Initial_Tray_Count : constant Tray_Slot := 3;
   Overkill_Offset : constant := 10;
   Max_Change_Rolls : constant := 32;

   --  Match the bits in OpenReflux.Challenges, which depends on this package.
   --  Challenges applies Glass_Cannon (4) and High_Roller (16) to the config.
   Mut_Dual_Rules      : constant Interfaces.Unsigned_16 := 1;
   Mut_All_Strong      : constant Interfaces.Unsigned_16 := 2;
   Mut_No_Peeks        : constant Interfaces.Unsigned_16 := 8;
   Mut_Volatile_Tray   : constant Interfaces.Unsigned_16 := 32;
   Mut_Chaos_Deck      : constant Interfaces.Unsigned_16 := 64;
   Mut_Sudden_Overkill : constant Interfaces.Unsigned_16 := 128;

   function Bit (Slot : Positive) return U8 is
     (Interfaces.Shift_Left (U8'(1), Slot - 1));

   function Has_Rule (Rules : Rule_Slots; Rule : Rule_Id) return Boolean is
     (Rules (1) = Rule or else Rules (2) = Rule);

   function Has_Rule (State : Match_State; Rule : Rule_Id) return Boolean is
     (Has_Rule (State.Active_Rules, Rule));

   function Coin_Multiplier (State : Match_State) return Positive is
     ((if Has_Rule (State, Rule_Double) then 2 else 1)
      * (if Has_Rule (State, Rule_Triple) then 3 else 1));

   function Current_Trick_Tax (State : Match_State) return Natural is
     (if Has_Rule (State, Rule_Trick_Tax)
      then (if State.Config.Puzzle_Legacy_Tax then 10 else 100) * Coin_Multiplier (State)
      else 0);

   function Extended (State : Match_State) return Boolean is
     (State.Config.Mode = Reflux_Extended);

   function Dual_Rules (Cfg : Match_Config) return Boolean is
     (Cfg.Dual_Rules_Always or else (Cfg.Mutator_Mask and Mut_Dual_Rules) /= 0
      or else (Cfg.Endless_Mode and then Cfg.Endless_Round >= 4));

   function Available (State : Match_State; Slot : Tray_Slot) return Boolean is
     (Slot <= State.Tray_Count
      and then State.Tray_Drinks (Slot) /= Drink_None
      and then (State.Tray_Consumed_Mask and Bit (Slot)) = 0);

   function Available_Count (State : Match_State) return Natural is
      Count : Natural := 0;
   begin
      for Slot in 1 .. State.Tray_Count loop
         if Available (State, Slot) then
            Count := Count + 1;
         end if;
      end loop;
      return Count;
   end Available_Count;

   function ABV (Drink : Drink_Id; Femme_Intox : Intox_Value) return ABV_Value is
     (case Drink is
         when Drink_None => 0,
         when Drink_Hellmouth | Drink_Lucifabsinthe | Drink_Belphemead |
              Drink_Asmoretto => 1,
         when Drink_Hellquila | Drink_Satavodka | Drink_Mammotreau |
              Drink_Leviavit | Drink_Beelzebourbon => 5,
         when Drink_Water => -3,
         when Drink_Hellspirytus => 9,
         when Drink_Astaquila => ABV_Value'Min (99, Integer'Max (1, Femme_Intox)));

   procedure Challenge_Bonus_Stats
     (State : Match_State; Base, Specials, Mult_X10, Bonus : out Natural) is
      Raw_ABVs : Tray_ABV_Array := [others => 0];
      Raw_Base : Integer := 0;
      Max_Same : Natural := 0;
      Miser_Mult : constant Positive := (if State.Config.Next_Round_Miser then 2 else 1);
   begin
      Specials := 0;
      for I in 1 .. State.Tray_Count loop
         Raw_ABVs (I) := ABV (State.Lineup_Drinks (I), State.Femme_Intox);
         Raw_Base := Raw_Base + Raw_ABVs (I);
         if State.Lineup_Drinks (I) in Drink_Lucifabsinthe .. Drink_Beelzebourbon
           | Drink_Astaquila
         then
            Specials := Specials + 1;
         end if;
         if State.Lineup_Drinks (I) /= Drink_None then
            declare
               Same : Positive := 1;
            begin
               for J in 1 .. I - 1 loop
                  if State.Lineup_Drinks (J) /= Drink_None and then Raw_ABVs (J) = Raw_ABVs (I) then
                     Same := Same + 1;
                  end if;
               end loop;
               Max_Same := Natural'Max (Max_Same, Same);
            end;
         end if;
      end loop;
      Mult_X10 := (if Max_Same >= 3 then 20 elsif Max_Same = 2 then 15 else 10);
      Base := Natural'Max (0, Raw_Base);
      declare
         Total : constant Integer := Raw_Base + Integer (Specials) * 5;
      begin
         Bonus := (if Total <= 0 then 0
                   else (Natural (Total) * Mult_X10 / 10) * Coin_Multiplier (State) * Miser_Mult);
      end;
   end Challenge_Bonus_Stats;

   function Femme_Cap (Cfg : Match_Config) return Max_Cap_Value is
      Caps : constant array (1 .. 4, 0 .. 2) of Max_Cap_Value :=
        [[6, 12, 18], [36, 42, 48], [66, 72, 78], [108, 138, 168]];
      Stage5_Caps : constant array (0 .. 98) of Max_Cap_Value :=
        [6, 7, 8, 9, 10, 11, 12, 13,
         23, 24, 25, 26, 27, 28, 29, 30, 31,
         42, 43, 44, 45, 46, 47, 48, 49, 50,
         62, 63, 64, 65, 66, 67, 68, 69, 70,
         83, 84, 85, 86, 87, 88, 89, 90, 91,
         105, 106, 107, 108, 109, 110, 111, 112, 113,
         128, 129, 130, 131, 132, 133, 134, 135, 136,
         152, 153, 154, 155, 156, 157, 158, 159, 160,
         177, 178, 179, 180, 181, 182, 183, 184, 185,
         203, 204, 205, 206, 207, 208, 209, 210, 211,
         230, 231, 232, 233, 234, 235, 236, 237, 238,
         258];
      Base : Natural;
   begin
      if Cfg.Endless_Mode then
         return Max_Cap_Value'Min
           (Max_Cap_Value'Last,
            12 + Natural'Min (Cfg.Endless_Round, (Max_Cap_Value'Last - 12) / 7 + 1) * 7);
      end if;
      case Cfg.Story_Stage is
         when 1 .. 4 =>
            Base := Caps (Cfg.Story_Stage, Natural'Min (2, Cfg.Round_Index));
         when 5 =>
            Base := Stage5_Caps (Cfg.Round_Index);
         when 6 =>
            Base := Gauntlet_Round_Cap (Cfg.Round_Index + 1, Cfg.Difficulty, Cfg.Seals);
      end case;
      if Cfg.Story_Stage /= 6 and then Cfg.Difficulty = Diff_Strong then
         Base := Base * 3 / 2;
      end if;
      if Cfg.Ascension_Level >= 7 then
         Base := Base * 125 / 100;
      elsif Cfg.Ascension_Level in 4 .. 6 then
         Base := Base * 110 / 100;
      end if;
      return Max_Cap_Value'Min (Max_Cap_Value'Last, Base);
   end Femme_Cap;

   procedure Add_Coins (State : in out Match_State; Amount : Natural) is
   begin
      State.Coins := Coin_Balance'Min (Coin_Balance'Last, State.Coins + Amount);
   end Add_Coins;

   procedure Add_Intox (Intox : in out Intox_Value; Delta_Intox : Integer) is
   begin
      Intox := Intox_Value'Max (0, Intox_Value'Min (Intox_Value'Last, Intox + Delta_Intox));
   end Add_Intox;

   procedure Refresh_Warning (State : in out Match_State) is
      Offset : constant Natural :=
        (if Extended (State) then Effective_Danger_Offset (State.Config.Seals) else 4);
   begin
      State.Rim_Glow_Warn := State.Player_Intox > 0 and then State.Player_Intox >= State.Player_Max - Offset;
   end Refresh_Warning;

   procedure End_Match (State : in out Match_State; Outcome : Match_Outcome) is
   begin
      if Outcome in Outcome_Player_Win | Outcome_Player_Overkill_Win | Outcome_Draw then
         declare
            Reward : Natural := (State.Player_Intox + State.Femme_Intox) * 2;
            Miser_Mult : constant Positive := (if State.Config.Next_Round_Miser then 2 else 1);
         begin
            if Outcome = Outcome_Player_Overkill_Win and then State.Femme_Intox > State.Femme_Max then
               Reward := Reward + (State.Femme_Intox - State.Femme_Max) * 5;
            end if;
            if Outcome = Outcome_Player_Overkill_Win and then Extended (State) then
               Reward := Reward + Gilded_Overkill_Bonus (State.Config.Relics);
            end if;
            Add_Coins (State, Reward * Coin_Multiplier (State) * Miser_Mult);
         end;
      end if;
      State.Outcome := Outcome;
      State.Phase := Phase_Match_Over;
      State.Player_Picks_Remaining := 0;
      State.Femme_Picks_Remaining := 0;
      State.Pending_Femme_Slot := 0;
      State.Rule_Draft_Pending := False;
      State.Candidate_Rules := [others => Rule_None];
   end End_Match;

   procedure Resolve_KO (State : in out Match_State) is
      Player_Overkill : constant Boolean := State.Player_Intox >= State.Player_Max + Overkill_Offset;
      Femme_Overkill : constant Boolean := State.Femme_Intox >= State.Femme_Max + Overkill_Offset;
      Player_Bust, Femme_Bust : Boolean;
   begin
      if not Player_Overkill and then State.Player_Intox >= State.Player_Max and then State.Iron_Stomach_Ready then
         State.Iron_Stomach_Ready := False;
         State.Player_Intox := Intox_Value'Max (0, State.Player_Max - 1);
      end if;
      if not Femme_Overkill and then State.Femme_Intox >= State.Femme_Max and then Has_Rule (State, Rule_Last_Call) then
         State.Femme_Intox := Intox_Value'Max (0, State.Femme_Max - 6);
      end if;
      Player_Bust := State.Player_Intox >= State.Player_Max;
      Femme_Bust := State.Femme_Intox >= State.Femme_Max;
      if Player_Bust and then Femme_Bust then
         End_Match (State, Outcome_Draw);
      elsif Player_Overkill then
         End_Match (State, Outcome_Player_Overkill_Loss);
      elsif Femme_Overkill then
         End_Match (State, Outcome_Player_Overkill_Win);
      elsif Player_Bust then
         End_Match (State, Outcome_Player_Loss);
      elsif Femme_Bust then
         End_Match (State, Outcome_Player_Win);
      end if;
   end Resolve_KO;

   subtype Sin_Drink is Drink_Id range Drink_Lucifabsinthe .. Drink_Beelzebourbon;

   procedure Roll_Bottle
     (RNG : in out Random.RNG_State; Mode : Ruleset_Mode;
      Eligible, Boost : Random.Drink_Mask;
      Pity : in out Random.Bottle_Pity_State;
      Selected : out Drink_Id) is
      Weights : array (Drink_Id) of Natural := [others => 0];
      Total_Weight : Natural := 0;
      Roll : Natural;
   begin
      if Mode = Reflux_Extended then
         Random.Roll_Bottle_Weighted (RNG, Pity, Eligible, Boost, Selected);
      else
         Selected := Drink_None;
         for Drink in Drink_Id loop
            if Eligible (Drink) then
               Weights (Drink) := (if Boost (Drink) then 2 else 1);
               Total_Weight := Total_Weight + Weights (Drink);
            end if;
         end loop;
         if Total_Weight = 0 then return; end if;
         Roll := Random.Next_Range (RNG, Random.Stream_Bottles, 1, Total_Weight);
         for Drink in Drink_Id loop
            if Roll <= Weights (Drink) then
               Selected := Drink;
               return;
            end if;
            Roll := Roll - Weights (Drink);
         end loop;
      end if;
   end Roll_Bottle;

   procedure Roll_Lineup
     (Cfg : Match_Config; Count : Tray_Slot; Rules : Rule_Slots; RNG : in out Random.RNG_State;
      Pity : in out Random.Bottle_Pity_State; Drinks : out Tray_Drink_Array)
   is
      Roll : constant Natural := Random.Next_Percent (RNG, Random.Stream_Bottles);
      Sudden_Death : constant Boolean := Has_Rule (Rules, Rule_Sudden_Death);
      Strong_Count : constant Natural :=
        (if Sudden_Death or else
           (Cfg.Mode = Reflux_Extended and then (Cfg.Mutator_Mask and Mut_All_Strong) /= 0) then Count
         elsif Roll < 45 then 1 elsif Roll < 90 then 2 elsif Roll < 95 then 0 else 3);
      Eligible_Weak : Random.Drink_Mask := [Drink_Hellmouth => True, others => False];
      Eligible_Strong : Random.Drink_Mask := [Drink_Hellquila => True, others => False];
      Boost : Random.Drink_Mask := [others => False];

   begin
      Eligible_Strong (Drink_Hellspirytus) := Sudden_Death;
      Eligible_Weak (Drink_Water) := Has_Rule (Rules, Rule_Water_Chaser);
      for Drink in Sin_Drink loop
         declare
            Mask : constant U8 := Bit (Drink_Id'Pos (Drink) - Drink_Id'Pos (Sin_Drink'First) + 1);
         begin
            if (Cfg.Sin_Unlocked_Mask and Mask) /= 0 then
               if ABV (Drink, 0) <= 1 then
                  Eligible_Weak (Drink) := True;
               else
                  Eligible_Strong (Drink) := True;
               end if;
               Boost (Drink) := (Cfg.Sin_V_Boost_Mask and Mask) /= 0;
            end if;
         end;
      end loop;
      Drinks := [others => Drink_None];
      for Slot in 1 .. Count loop
         if Slot <= Strong_Count then
            Roll_Bottle (RNG, Cfg.Mode, Eligible_Strong, Boost, Pity, Drinks (Slot));
         else
            Roll_Bottle (RNG, Cfg.Mode, Eligible_Weak, Boost, Pity, Drinks (Slot));
         end if;
      end loop;
   end Roll_Lineup;

   procedure Apply_Drink_Transforms
     (Drinks : in out Tray_Drink_Array; Count : Tray_Slot; Rules : Rule_Slots;
      RNG : in out Random.RNG_State; Ferment_Stacks : in out Ferment_Stack_Array)
   is
      Armageddon : constant Boolean := Has_Rule (Rules, Rule_Armageddon);
      Water_Chaser : constant Boolean := Has_Rule (Rules, Rule_Water_Chaser);
      Hellspirytus : constant Boolean := Has_Rule (Rules, Rule_Hellspirytus);
      Astaquila : constant Boolean := Has_Rule (Rules, Rule_Astaquila);
   begin
      for Slot in 1 .. Count loop
         declare
            Original : constant Drink_Id := Drinks (Slot);
            Drink : Drink_Id := Original;
         begin
            if Armageddon then
               if ABV (Drink, 0) >= 5 then
                  Drink := Drink_Hellspirytus;
               elsif ABV (Drink, 0) <= 1 then
                  Drink := Drink_Water;
               end if;
            end if;
            if Water_Chaser and then Random.Next_Percent (RNG, Random.Stream_Bottles) < 30 then
               Drink := Drink_Water;
            end if;
            if Hellspirytus and then
              (Drink = Drink_Hellmouth or else
               (ABV (Drink, 0) >= 5 and then Random.Next_Percent (RNG, Random.Stream_Bottles) < 20))
            then
               Drink := Drink_Hellspirytus;
            end if;
            if Astaquila and then Drink = Drink_Hellquila then
               Drink := Drink_Astaquila;
            end if;
            if Drink /= Original then
               Drinks (Slot) := Drink;
               Ferment_Stacks (Slot) := 0;
            end if;
         end;
      end loop;
   end Apply_Drink_Transforms;

   procedure Reroll_Lineup (State : in out Match_State; RNG : in out Random.RNG_State) is
   begin
      Roll_Lineup (State.Config, State.Tray_Count, State.Active_Rules, RNG,
                   State.Bottle_Pity, State.Lineup_Drinks);
      Apply_Drink_Transforms (State.Lineup_Drinks, State.Tray_Count, State.Active_Rules,
                              RNG, State.Chemistry.Ferment_Stacks);
   end Reroll_Lineup;

   function Specials_Count (State : Match_State) return Natural is
      Count : Natural := 0;
   begin
      for Index in 1 .. 7 loop
         if (State.Config.Sin_Unlocked_Mask and Bit (Index)) /= 0 then
            Count := Count + 1;
         end if;
      end loop;
      return Count;
   end Specials_Count;

   function Fam_Table_Level (Stage : Positive; Round_Index : Natural) return Positive is
     (case Stage is
         when 1 .. 4 => Stage,
         when 5 => (if Round_Index mod 10 = 9 then 4
                    elsif Round_Index <= 25 then 1
                    elsif Round_Index <= 52 then 2 else 3),
         when others => 4);

   function Rule_Weight (State : Match_State; Rule : Rule_Id) return Natural is
      Level : constant Positive range 1 .. 4 :=
        Fam_Table_Level (State.Config.Story_Stage, State.Config.Round_Index);
      Half_Full : constant Boolean := State.Femme_Intox * 2 >= State.Femme_Max;
   begin
      case Rule is
         when Rule_None => return 0;
         when Rule_Double => return (case Level is when 1 => 20, when 2 => 10, when 3 .. 4 => 0);
         when Rule_Triple => return (if Level >= 3 then 10 else 0);
         when Rule_Water_Chaser => return (if Level <= 2 then 5 else 0);
         when Rule_Hellspirytus => return (if Level = 1 then 20 else 0);
         when Rule_Astaquila =>
            return (if Level >= 3 and then State.Config.Fragment_Seen and then Half_Full then 20 else 0);
         when Rule_Chaos_Trick =>
            return (if Specials_Count (State) >= 2 then 10 else 0);
         when Rule_Sudden_Death | Rule_Brain_Fog =>
            return (case Level is when 1 => 0, when 2 => 15, when 3 .. 4 => 10);
         when Rule_Armageddon | Rule_Limit =>
            return (case Level is when 1 .. 2 => 0, when 3 => 15, when 4 => 10);
         when Rule_Trick_Tax => return (if Level >= 2 then 15 else 0);
         when Rule_Demons_Decree => return (if Level >= 3 then 15 else 0);
         when Rule_Hangover | Rule_Femmes_Blessing => return (if Level = 4 then 15 else 0);
         when Rule_Last_Call => return (if Level < 3 then 0 elsif Half_Full then 20 else 10);
      end case;
   end Rule_Weight;

   function Is_Bottle_Rule (Rule : Rule_Id) return Boolean is
     (Rule in Rule_Water_Chaser | Rule_Hellspirytus | Rule_Astaquila
      | Rule_Sudden_Death | Rule_Armageddon);

   function Can_Pair (First, Second : Rule_Id) return Boolean is
     (First /= Second
      and then not (Is_Bottle_Rule (First) and then Is_Bottle_Rule (Second)));

   function Choose_Rule
     (State : Match_State; RNG : in out Random.RNG_State; Exclude : Rule_Id := Rule_None;
      Partner : Rule_Id := Rule_None)
      return Rule_Id
   is
      Weights : array (Rule_Id) of Natural := [others => 0];
      Total : Natural := 0;
      Roll : Natural;
   begin
      for Rule in Rule_Id loop
         if Rule /= Exclude
           and then (Partner = Rule_None or else Can_Pair (Rule, Partner))
           and then (for all Active of State.Active_Rules => Active = Rule_None or else Can_Pair (Rule, Active))
           and then (for all Candidate of State.Candidate_Rules => Rule /= Candidate)
         then
            Weights (Rule) := Rule_Weight (State, Rule);
            if (case State.Config.Ai_Personality is
                  when 0 => False,
                  when 1 => State.Player_Card_Plays >= 2
                    and then Rule in Rule_Brain_Fog | Rule_Trick_Tax,
                  when 2 => Rule in Rule_Double | Rule_Triple | Rule_Armageddon | Rule_Chaos_Trick,
                  when 3 => Rule in Rule_Limit | Rule_Demons_Decree)
            then
               Weights (Rule) := 2 * Weights (Rule);
            end if;
            Total := Total + Weights (Rule);
         end if;
      end loop;
      if Total > 0 then
         Roll := Random.Next_Range (RNG, Random.Stream_Femme_AI, 1, Total);
         for Rule in Rule_Id loop
            if Roll <= Weights (Rule) then
               return Rule;
            end if;
            Roll := Roll - Weights (Rule);
         end loop;
      end if;
      return Rule_None;
   end Choose_Rule;

   procedure Install_Rule (State : in out Match_State; Rule : Rule_Id);

   procedure Fill_Rule_Slots (State : in out Match_State; RNG : in out Random.RNG_State) is
   begin
      for Slot in State.Active_Rules'Range loop
         if State.Active_Rules (Slot) = Rule_None then
            Install_Rule (State, Choose_Rule (State, RNG));
         end if;
      end loop;
   end Fill_Rule_Slots;

   procedure Apply_Astaquila (State : in out Match_State) is
   begin
      State.Pre_Astaquila_Femme_Intox := State.Femme_Intox;
      State.Femme_Intox := State.Femme_Intox / 2;
   end Apply_Astaquila;

   procedure Add_Card (State : in out Match_State; Card : Card_Id;
                       Tier : Play_Tier; TTL : Natural := 0);
   procedure Deal_Basic_Card (State : in out Match_State; RNG : in out Random.RNG_State);
   procedure Randomize_Hand (State : in out Match_State; RNG : in out Random.RNG_State);

   procedure Begin_Match
     (State : out Match_State; Cfg : Match_Config; RNG : in out Random.RNG_State)
   is
   begin
      State := (Config => Cfg, Player_Max => Cfg.Player_Base_Max,
                Femme_Max => Femme_Cap (Cfg), Coins => Cfg.Coins,
                Tray_Count => Initial_Tray_Count, others => <>);
      State.Active_Clip_Id := 4;
      State.Free_Changes_Left := 1 + Cfg.Active_Cursed_Count + Boolean'Pos (Cfg.Intolerant_Soul);
      if Cfg.One_Drink_Buff then
         State.Player_Intox := 1;
         State.Femme_Intox := 1;
         State.Rule_Gauge := 1;
      end if;
      if Extended (State) then
         Random.Init_Card_Bag (RNG, State.Bag);
      end if;
      if Extended (State) and then Has_Relic (Cfg.Relics, Iron_Stomach) then
         State.Player_Max := Max_Cap_Value'Min (Max_Cap_Value'Last, State.Player_Max + 6);
         State.Iron_Stomach_Ready := True;
      end if;
      if Extended (State) and then Cfg.Story_Stage = 6 then
         State.Locked_Permanent_Rule := Round_Stage_Is_Compound_Boss (Cfg.Round_Index + 1, Cfg.Seals);
         if Finale_Last_Call (Cfg.Round_Index + 1, Cfg.Seals) then
            State.Active_Rules := [Rule_Last_Call, Rule_Double];
            State.Locked_Permanent_Rule := True;
         elsif State.Locked_Permanent_Rule then
            State.Active_Rules (1) := Choose_Rule (State, RNG);
         end if;
      end if;
      if State.Active_Rules (1) = Rule_None
        and then ((Cfg.Mutator_Mask and Mut_Sudden_Overkill) /= 0 or else Cfg.Ascension_Level >= 8)
      then
         State.Active_Rules (1) := Rule_Sudden_Death;
      end if;
      if Extended (State) and then Dual_Rules (Cfg) then
         Fill_Rule_Slots (State, RNG);
         if Cfg.Endless_Mode and then Cfg.Endless_Round mod 3 = 0 then
            State.Locked_Permanent_Rule := True;
         end if;
      end if;
      if Has_Rule (State, Rule_Astaquila) and then State.Pre_Astaquila_Femme_Intox < 0 then
         Apply_Astaquila (State);
      end if;
      Reroll_Lineup (State, RNG);
      for I in 1 .. Cfg.Starting_Cards loop
         Deal_Basic_Card (State, RNG);
      end loop;
      if Cfg.Next_Round_Blessed then
         declare
            Choices : constant array (1 .. 3) of Card_Id :=
              [Card_Check, Card_Double_Fist, Card_Cool_Off];
            C : constant Card_Id := Choices (Random.Next_Range (RNG, Random.Stream_Cards, 1, 3));
         begin
            Add_Card (State, C, Card_Tier'Max (Cfg.Active_Lost_Tier + 1, Cfg.Soul_Trick_Ranks (C)));
         end;
      end if;
      if (Cfg.Mutator_Mask and Mut_Chaos_Deck) /= 0 then
         Randomize_Hand (State, RNG);
      end if;
      Refresh_Warning (State);
   end Begin_Match;

   function Current_Change_Cost (State : Match_State) return Coin_Balance is
      Base_Cost : constant Positive :=
        (case State.Config.Story_Stage is
            when 1 => 10, when 2 => 20, when 3 => 30, when 4 => 40,
            when 5 => (if State.Config.Round_Index >= 10 then 60 else 50),
            when 6 => 50);
      Paid_Step : constant Positive := Natural'Min (20, State.Changes_Used_This_Turn) + 1;
      Raw_Cost : constant Natural := Paid_Step * Base_Cost * Coin_Multiplier (State)
        + (if Extended (State) then Change_Cost_Surcharge (State.Config.Seals) else 0);
   begin
      return Coin_Balance'Min (Coin_Balance'Last, Raw_Cost);
   end Current_Change_Cost;

   procedure Change_Lineup
     (State : in out Match_State; RNG : in out Random.RNG_State; Paid_OK : out Boolean)
   is
      Free : constant Boolean := State.Free_Changes_Left > 0;
      Cost : constant Coin_Balance := Current_Change_Cost (State);
      Drinks : Tray_Drink_Array;
      Pity : Random.Bottle_Pity_State := State.Bottle_Pity;
      Chemistry : Tray_Chemistry_State;
   begin
      Paid_OK := False;
      if State.Phase /= Phase_Lineup_And_Change or else State.Rule_Draft_Pending then
         return;
      end if;
      if not Free and then State.Coins < Cost then
         return;
      end if;
      for Attempt in 1 .. Max_Change_Rolls loop
         Roll_Lineup (State.Config, State.Tray_Count, State.Active_Rules, RNG, Pity, Drinks);
         Apply_Drink_Transforms (Drinks, State.Tray_Count, State.Active_Rules,
                                 RNG, Chemistry.Ferment_Stacks);
         if not Extended (State)
           or else not Random.Paid_Change_Matches_Lineup
             (State.Lineup_Drinks (1), State.Lineup_Drinks (2), State.Lineup_Drinks (3),
              Drinks (1), Drinks (2), Drinks (3))
         then
            if Free then
               State.Free_Changes_Left := State.Free_Changes_Left - 1;
            else
               State.Coins := State.Coins - Cost;
               State.Changes_Used_This_Turn := Natural'Min (20, State.Changes_Used_This_Turn) + 1;
            end if;
            State.Lineup_Drinks := Drinks;
            State.Bottle_Pity := Pity;
            State.Chemistry := Chemistry;
            State.Tray_Peeked_Mask := 0;
            Paid_OK := True;
            return;
         end if;
      end loop;
   end Change_Lineup;

   function Passive (Card : Card_Id) return Boolean is
     (Card = Card_Demons_Liver or else Card = Card_Bad_Buzz);

   procedure Remove_Card (State : in out Match_State; Slot : Hand_Slot) is
   begin
      for I in Slot .. State.Hand_Count - 1 loop
         State.Hand (I) := State.Hand (I + 1);
      end loop;
      State.Hand (State.Hand_Count) := (others => <>);
      State.Hand_Count := State.Hand_Count - 1;
   end Remove_Card;

   procedure Add_Card (State : in out Match_State; Card : Card_Id;
                       Tier : Play_Tier; TTL : Natural := 0) is
   begin
      if State.Hand_Count < State.Config.Max_Hand_Size then
         State.Hand_Count := State.Hand_Count + 1;
         State.Hand (State.Hand_Count) := (Card, Tier, TTL, True);
      else
         Add_Coins (State, 10);
      end if;
   end Add_Card;

   procedure Deal_Basic_Card (State : in out Match_State; RNG : in out Random.RNG_State) is
      C : Card_Id;
      Base_Tier : constant Play_Tier := State.Config.Active_Lost_Tier + 1;
   begin
      if Extended (State) then
         Random.Draw_Basic_Card (RNG, State.Bag, C);
      else
         declare
            Roll : constant Natural := Random.Next_Percent (RNG, Random.Stream_Cards);
         begin
            C := (if Roll < 70 then Card_Check elsif Roll < 90 then Card_Double_Fist else Card_Cool_Off);
         end;
      end if;
      declare
         Upgrade : constant Card_Tier :=
           State.Config.Soul_Trick_Ranks (C);
      begin
         Add_Card (State, C, Card_Tier'Max (Base_Tier, Upgrade));
      end;
   end Deal_Basic_Card;

   function Base_Check_Tier (State : Match_State) return Play_Tier is
     (Card_Tier'Max (State.Config.Active_Lost_Tier + 1,
       State.Config.Soul_Trick_Ranks (Card_Check)));

   function Random_Card (RNG : in out Random.RNG_State) return Card_Id is
      Choices : constant array (1 .. 10) of Card_Id :=
        [Card_Check, Card_Cool_Off, Card_Demons_Blessing, Card_Heaven_Or_Hell,
         Card_Doping, Card_Resetting_Shot, Card_Double_Fist,
         Card_Bell_Of_Confusion, Card_Breakthrough, Card_Pukey_Kiss];
   begin
      return Choices (Random.Next_Range (RNG, Random.Stream_Cards, 1, Choices'Last));
   end Random_Card;

   procedure Randomize_Hand (State : in out Match_State; RNG : in out Random.RNG_State) is
   begin
      for I in 1 .. State.Hand_Count loop
         if State.Hand (I).Active and then not Passive (State.Hand (I).Card) then
            State.Hand (I).Card := Random_Card (RNG);
         end if;
      end loop;
   end Randomize_Hand;

   procedure Refresh_Limit_Allowed
     (State : in out Match_State; RNG : in out Random.RNG_State)
   is
      Choices : array (Hand_Slot) of Card_Id := [others => Card_None];
      Count : Natural := 0;
   begin
      State.Limit_Allowed_Card := Card_None;
      if not Has_Rule (State, Rule_Limit) then
         return;
      end if;
      for Item of State.Hand loop
         if Item.Active and then Item.Card /= Card_None and then not Passive (Item.Card)
           and then (for all Choice of Choices => Choice /= Item.Card)
         then
            Count := Count + 1;
            Choices (Count) := Item.Card;
         end if;
      end loop;
      if Count > 0 then
         State.Limit_Allowed_Card :=
           Choices (Random.Next_Range (RNG, Random.Stream_Cards, 1, Count));
      end if;
   end Refresh_Limit_Allowed;

   procedure Peek_Another (State : in out Match_State; RNG : in out Random.RNG_State) is
      Slots : array (Tray_Slot) of Tray_Slot := [others => 1];
      Count : Natural := 0;
   begin
      for I in 1 .. State.Tray_Count loop
         if Available (State, I) and then (State.Tray_Peeked_Mask and Bit (I)) = 0 then
            Count := Count + 1;
            Slots (Count) := I;
         end if;
      end loop;
      if Count > 0 then
         State.Tray_Peeked_Mask := State.Tray_Peeked_Mask or
           Bit (Slots (Random.Next_Range (RNG, Random.Stream_Cards, 1, Count)));
      end if;
   end Peek_Another;

   procedure Confirm_Shuffle (State : in out Match_State; RNG : in out Random.RNG_State) is
      Base, Specials, Mult_X10, Bonus : Natural;
      Check_Tier : constant Play_Tier := Base_Check_Tier (State);
   begin
      if State.Phase /= Phase_Lineup_And_Change or else State.Rule_Draft_Pending then
         return;
      end if;
      Challenge_Bonus_Stats (State, Base, Specials, Mult_X10, Bonus);
      Add_Coins (State, Bonus);
      State.Phase := Phase_Shuffle_And_Chemistry;
      State.Active_Clip_Id := 5;
      State.Round_Player_ABV := 0;
      State.Round_Femme_ABV := 0;
      State.Tray_Drinks := State.Lineup_Drinks;
      for I in reverse 2 .. State.Tray_Count loop
         declare
            J : constant Tray_Slot := Random.Next_Range (RNG, Random.Stream_Bottles, 1, I);
            D : constant Drink_Id := State.Tray_Drinks (I);
         begin
            State.Tray_Drinks (I) := State.Tray_Drinks (J);
            State.Tray_Drinks (J) := D;
         end;
      end loop;
      State.Tray_Consumed_Mask := 0;
      for I in 1 .. State.Tray_Count loop
         State.Tray_Base_ABVs (I) := ABV (State.Tray_Drinks (I), State.Femme_Intox);
         declare
            V : Integer := State.Tray_Base_ABVs (I);
         begin
            if V > 0 then
               V := V * Coin_Multiplier (State) + 2 * State.Chemistry.Ferment_Stacks (I);
            end if;
            State.Tray_Effective_ABVs (I) := ABV_Value'Min (99, V);
         end;
      end loop;
      Evaluate_Tray_Adjacency (State.Tray_Drinks, State.Tray_Base_ABVs,
                               State.Tray_Count, Extended (State), State.Chemistry);
      if State.Tray_Count >= 3 and then (State.Config.Mutator_Mask and Mut_Volatile_Tray) /= 0 then
         State.Chemistry.Volatile_Adjacent_Mask := 2#0011#;
      end if;
      for Drink of State.Pending_Draws loop
         if Drink /= Drink_None then
            declare
               C : constant Card_Id :=
                 (case Drink is
                     when Drink_Lucifabsinthe => Card_Heaven_Or_Hell,
                     when Drink_Belphemead => Card_Bell_Of_Confusion,
                     when Drink_Asmoretto => Card_Pukey_Kiss,
                     when Drink_Satavodka => Card_Breakthrough,
                     when Drink_Mammotreau => Card_Demons_Blessing,
                     when Drink_Leviavit => Card_Resetting_Shot,
                     when Drink_Beelzebourbon => Card_Doping,
                     when others => Card_None);
            begin
               if C = Card_None then
                  Deal_Basic_Card (State, RNG);
               else
                  Add_Card (State, C, Card_Tier'Max (1, State.Config.Soul_Trick_Ranks (C)));
               end if;
            end;
         end if;
      end loop;
      State.Pending_Draws := [others => Drink_None];
      for I in 1 .. State.Bonus_Checks_Pending loop
         Add_Card (State, Card_Check, Check_Tier);
      end loop;
      State.Bonus_Checks_Pending := 0;
      if State.Pukey_Kiss_Post_Checks >= 0 then
         State.Hand := [others => (others => <>)];
         State.Hand_Count := 0;
         for I in 1 .. State.Pukey_Kiss_Post_Checks loop
            Add_Card (State, Card_Check, Check_Tier);
         end loop;
         State.Pukey_Kiss_Post_Checks := -1;
      end if;
      if Has_Rule (State, Rule_Chaos_Trick) or else (State.Config.Mutator_Mask and Mut_Chaos_Deck) /= 0 then
         Randomize_Hand (State, RNG);
      end if;
      if Has_Rule (State, Rule_Hangover) and then State.Hand_Count > 0 then
         declare
            I : constant Hand_Slot := Random.Next_Range (RNG, Random.Stream_Cards, 1, State.Hand_Count);
         begin
            State.Hand (I) := (Card_Bad_Buzz, 1, 2, True);
         end;
      end if;
      Refresh_Limit_Allowed (State, RNG);
      if Extended (State) and then Has_Relic (State.Config.Relics, Bartenders_Ear)
        and then (State.Config.Mutator_Mask and Mut_No_Peeks) = 0
      then
         Peek_Another (State, RNG);
      end if;
      State.Phase := Phase_Prep_Cards;
      State.Card_Played_This_Turn := False;
      State.Player_Picks_Remaining := 1;
      State.Femme_Picks_Remaining := 1;
      State.Femme_Defeat_Sealed := False;
   end Confirm_Shuffle;

   procedure Enter_Glass_Pick (State : in out Match_State) is
   begin
      if State.Player_Max = 0 or else State.Cool_Off_Count_This_Match >= 3 then
         End_Match (State, Outcome_Self_Pollution);
      elsif State.Player_Picks_Remaining = 0 then
         State.Phase := Phase_Resolution_And_Rules;
      else
         State.Phase := Phase_Glass_Pick;
      end if;
   end Enter_Glass_Pick;

   procedure Play_Card
     (State : in out Match_State; RNG : in out Random.RNG_State;
      Slot : Hand_Slot; Target_Tray : Tray_Slot; Played : out Boolean)
   is
      C : Card_Id;
      T : Play_Tier;
      Chance : Natural;
      Lost : Natural;
      Terminal : Boolean := False;
      Tax : constant Natural := Current_Trick_Tax (State);
   begin
      Played := False;
      if State.Phase /= Phase_Prep_Cards or else Slot > State.Hand_Count
        or else not State.Hand (Slot).Active or else Passive (State.Hand (Slot).Card)
        or else State.Hand (Slot).Card = Card_None or else State.Hand (Slot).Tier = 0
        or else (Has_Rule (State, Rule_Limit) and then State.Limit_Allowed_Card /= Card_None
                 and then State.Hand (Slot).Card /= State.Limit_Allowed_Card)
      then return; end if;
      C := State.Hand (Slot).Card;
      if C = Card_Check and then (State.Config.Mutator_Mask and Mut_No_Peeks) /= 0 then
         return;
      end if;
      T := State.Hand (Slot).Tier;
      declare
         Fog_Add : constant Integer := (if Has_Rule (State, Rule_Brain_Fog) then 20 else 0);
         Req : Integer := 0;
      begin
         case C is
            when Card_Check | Card_Breakthrough | Card_Heaven_Or_Hell | Card_Demons_Blessing =>
               Req := (if C = Card_Check then 1 elsif C = Card_Demons_Blessing then 10 else 2)
                 + 12 * (T - 1) + Fog_Add;
               if not Available (State, Target_Tray) then return; end if;
            when Card_Doping => Req := 1 + 12 * (T - 1) + Fog_Add;
            when Card_Double_Fist =>
               Req := 2 + 12 * (T - 1) + Fog_Add;
               if Available_Count (State) < 2 then return; end if;
            when Card_Cool_Off | Card_Resetting_Shot => Req := 2 + 12 * (T - 1) + Fog_Add;
            when Card_Bell_Of_Confusion => Req := 10 + 12 * (T - 1) + Fog_Add;
            when Card_Pukey_Kiss =>
               Req := Integer (State.Player_Max) -
                 (if Extended (State) and then Is_Seal_Active (State.Config.Seals, Luxuria)
                  then Effective_Danger_Offset (State.Config.Seals) else 5 - T) + Fog_Add;
            when others => null;
         end case;
         if State.Config.Next_Round_Blessed then
            Req := Integer'Max (0, Req - 3);
         end if;
         if State.Player_Intox < Req then return; end if;
      end;
      if State.Coins >= Tax then
         State.Coins := State.Coins - Tax;
      elsif State.Config.Puzzle_Legacy_Tax then
         Add_Intox (State.Player_Intox, 1);
      else
         return;
      end if;
      Remove_Card (State, Slot);
      case C is
         when Card_Check =>
            State.Tray_Peeked_Mask := State.Tray_Peeked_Mask or Bit (Target_Tray);
            Chance := (case T is when 1 => 0, when 2 => 30, when 3 => 60, when 4 => 90);
            if Chance > 0 and then Random.Next_Percent (RNG, Random.Stream_Cards) < Chance then Peek_Another (State, RNG); end if;
         when Card_Cool_Off =>
            Add_Intox (State.Player_Intox, (if T = 4 then -10 else -8));
            Lost := (case T is when 1 => 3, when 2 => 2, when others => 1);
            Lost := Natural'Min (Lost, State.Player_Max);
            State.Player_Max := Max_Cap_Value'Max (0, State.Player_Max - Lost);
            if State.Cool_Off_Count_This_Match < Natural'Last then
               State.Cool_Off_Count_This_Match := State.Cool_Off_Count_This_Match + 1;
            end if;
            Add_Coins (State, Cool_Off_Refund (State.Config.Relics, Lost));
         when Card_Demons_Blessing =>
            if State.Tray_Effective_ABVs (Target_Tray) > 0 then
               State.Tray_Effective_ABVs (Target_Tray) := ABV_Value'Min (99, State.Tray_Effective_ABVs (Target_Tray) * (T + 1));
            end if;
         when Card_Heaven_Or_Hell =>
            declare
               Water : constant Boolean := Random.Next_Percent (RNG, Random.Stream_Cards) < 50;
            begin
               State.Last_Coin_Flip_Water := Water;
               State.Tray_Drinks (Target_Tray) := (if Water then Drink_Water else Drink_Hellspirytus);
               State.Tray_Base_ABVs (Target_Tray) := ABV (State.Tray_Drinks (Target_Tray), State.Femme_Intox);
               State.Tray_Effective_ABVs (Target_Tray) :=
                 (if State.Tray_Base_ABVs (Target_Tray) > 0
                  then ABV_Value'Min (99, State.Tray_Base_ABVs (Target_Tray) * Coin_Multiplier (State))
                  else State.Tray_Base_ABVs (Target_Tray));
            end;
         when Card_Doping =>
            for I in 1 .. Natural'Max (1, State.Turn_Number - 1) loop
               Add_Card (State, Card_Demons_Liver, T, Demons_Liver_Turns (State.Config.Relics));
            end loop;
         when Card_Resetting_Shot =>
            declare I : Natural := 1; begin
               while I <= State.Hand_Count loop
                  if State.Hand (I).Card = Card_Bad_Buzz then Remove_Card (State, I); else I := I + 1; end if;
               end loop;
            end;
            Randomize_Hand (State, RNG);
            Chance := (case T is when 1 => 0, when 2 => 25, when 3 => 50, when 4 => 100);
            if Chance > 0 and then Random.Next_Percent (RNG, Random.Stream_Cards) < Chance then
               Add_Card (State, Card_Check, Base_Check_Tier (State));
            end if;
            Refresh_Limit_Allowed (State, RNG);
         when Card_Double_Fist =>
            Chance := (case T is when 1 => 0, when 2 => 10, when 3 => 25, when 4 => 50);
            State.Double_Fist_Halve := Chance > 0 and then Random.Next_Percent (RNG, Random.Stream_Cards) < Chance;
            State.Player_Picks_Remaining := 2; State.Femme_Picks_Remaining := 1; Terminal := True;
         when Card_Bell_Of_Confusion =>
            Chance := (case T is when 1 => 50, when 2 => 70, when 3 => 90, when 4 => 100);
            State.Player_Picks_Remaining := 1;
            State.Femme_Picks_Remaining := (if Random.Next_Percent (RNG, Random.Stream_Cards) < Chance then 2 else 1);
            Terminal := True;
         when Card_Breakthrough =>
            State.Tray_Consumed_Mask := State.Tray_Consumed_Mask or Bit (Target_Tray);
            State.Player_Picks_Remaining := 0; State.Femme_Picks_Remaining := 1; Terminal := True;
            State.Bonus_Checks_Pending := Natural'Min (3, State.Bonus_Checks_Pending +
              (case T is when 1 => 0,
                 when 2 => (if Random.Next_Percent (RNG, Random.Stream_Cards) < 50 then 1 else 0),
                 when 3 => 1, when 4 => 2));
         when Card_Pukey_Kiss =>
            State.Pukey_Kiss_Used := True; State.Pukey_Kiss_Post_Checks := T - 1; Terminal := True;
         when others => null;
      end case;
      State.Card_Played_This_Turn := True;
      if State.Player_Card_Plays < Natural'Last then
         State.Player_Card_Plays := State.Player_Card_Plays + 1;
      end if;
      Played := True;
      State.Active_Clip_Id := Interfaces.Unsigned_32 (20 + Card_Id'Pos (C));
      Refresh_Warning (State);
      if Terminal then
         State.Terminal_Card_Played := C;
         State.Terminal_Card_Tier := T;
         Enter_Glass_Pick (State);
      end if;
   end Play_Card;

   procedure Update_AI_Tell
     (State : in out Match_State; RNG : in out Random.RNG_State)
   is
   begin
      if State.Phase /= Phase_Glass_Pick or else State.Config.Ai_Personality = 0 then
         State.AI_Tell_Emote := Bluff_None;
         return;
      end if;

      declare
         Value : constant Integer := State.Tray_Effective_ABVs (State.Hover_Slot);
         Honest : constant Bluff_Emote :=
           (if Value <= 1 then Bluff_Bored_Low_ABV
            elsif Value >= 5 then Bluff_Excited_High_ABV
            else Bluff_Smirk);
         Roll : constant Natural := Random.Next_Percent (RNG, Random.Stream_Femme_AI);
      begin
         State.AI_Tell_Emote := Honest;
         case State.Config.Ai_Personality is
            when 0 => null;
            when 1 =>
               if Roll >= 80 then
                  State.AI_Tell_Emote := Bluff_Smirk;
               end if;
            when 2 =>
               if Roll >= 60 then
                  State.AI_Tell_Emote := Bluff_Emote'Val
                    (Random.Next_Range (RNG, Random.Stream_Femme_AI, 1, 4));
               end if;
            when 3 =>
               if Roll >= 65 then
                  State.AI_Tell_Emote :=
                    (case Honest is
                        when Bluff_Bored_Low_ABV => Bluff_Excited_High_ABV,
                        when Bluff_Excited_High_ABV => Bluff_Bored_Low_ABV,
                        when others => Honest);
               end if;
         end case;
      end;
   end Update_AI_Tell;

   procedure Refresh_Remaining_Effective_ABVs
     (Effective_ABVs : in out Tray_ABV_Array; Base_ABVs : Tray_ABV_Array;
      Ferment_Stacks : Ferment_Stack_Array; Count : Tray_Slot;
      Consumed_Mask : U8; Multiplier : Positive) is
   begin
      for I in 1 .. Count loop
         if (Consumed_Mask and Bit (I)) = 0 then
            Effective_ABVs (I) :=
              (if Base_ABVs (I) > 0
               then ABV_Value'Min (99, Base_ABVs (I) * Multiplier + 2 * Ferment_Stacks (I))
               else Base_ABVs (I));
         end if;
      end loop;
   end Refresh_Remaining_Effective_ABVs;

   function Greedy_Femme_Slot
     (State : Match_State; Consumed_Mask : U8; Effective_ABVs : Tray_ABV_Array)
      return Natural is
      Slot : Natural := 0;
      Best : Integer := Integer'First;
   begin
      for I in 1 .. State.Tray_Count loop
         if State.Tray_Drinks (I) /= Drink_None
           and then (Consumed_Mask and Bit (I)) = 0
           and then Effective_ABVs (I) > Best
         then
            Best := Effective_ABVs (I);
            Slot := I;
         end if;
      end loop;
      return Slot;
   end Greedy_Femme_Slot;

   function Choose_Femme_Slot (State : Match_State) return Natural is
      Slot : Natural := 0;
      Best_Priority : Natural := 0;
      Best_Score : Integer := Integer'First;
      Player_Used_Info : constant Boolean :=
        State.Player_Card_Plays > 0 or else State.Tray_Peeked_Mask /= 0;
      Decree : constant Boolean := Has_Rule (State, Rule_Demons_Decree);
   begin
      if State.Config.Ai_Personality = 0 then
         return Greedy_Femme_Slot (State, State.Tray_Consumed_Mask, State.Tray_Effective_ABVs);
      end if;

      for I in 1 .. State.Tray_Count loop
         if Available (State, I) then
            declare
               Value : constant Integer := State.Tray_Effective_ABVs (I);
               Priority : Natural;
               Score : Integer;
            begin
               case State.Config.Ai_Personality is
                  when 1 =>
                     Priority := Boolean'Pos
                       (State.Femme_Intox + (if Decree and then Value > 0 then -Value else Value)
                        < State.Femme_Max);
                     Score := (if Priority = 1 then Value else -Value);
                  when 2 =>
                     Priority := Boolean'Pos
                       (State.Tray_Drinks (I) in Drink_Lucifabsinthe .. Drink_Astaquila);
                     Score := abs Value;
                  when 3 =>
                     Priority := Boolean'Pos ((State.Tray_Peeked_Mask and Bit (I)) = 0);
                     Score := (if Player_Used_Info then -Value else Value);
                  when 0 =>
                     Priority := 0;
                     Score := Value;
               end case;
               if Priority > Best_Priority or else (Priority = Best_Priority and then Score > Best_Score) then
                  Slot := I;
                  Best_Priority := Priority;
                  Best_Score := Score;
               end if;
            end;
         end if;
      end loop;
      return Slot;
   end Choose_Femme_Slot;

   function Predict_Femme_Defeat_Sealed (State : Match_State) return Boolean is
      Sim_Mask : U8 := State.Tray_Consumed_Mask;
      --  On_Slot_Consumed updates both chemistry and base ABVs between picks.
      Sim_Chem : Tray_Chemistry_State := State.Chemistry;
      Sim_Base_ABVs : Tray_ABV_Array := State.Tray_Base_ABVs;
      Sim_Eff_ABVs : Tray_ABV_Array := State.Tray_Effective_ABVs;
      Upcoming_Femme : Integer := 0;
      Upcoming_Player_Splash : Integer := 0;
      Slot, Coins, Splash : Natural;
      Threshold : constant Integer := State.Femme_Max
        + (if Has_Rule (State, Rule_Last_Call) then Overkill_Offset else 0);
   begin
      if State.Outcome /= Outcome_Ongoing or else State.Player_Picks_Remaining /= 0
        or else State.Femme_Picks_Remaining = 0
        or else not ((State.Config.Story_Stage = 4 and then State.Config.Round_Index = 2)
                     or else (State.Config.Story_Stage = 5 and then State.Config.Round_Index = 98))
        or else Has_Rule (State, Rule_Demons_Decree)
      then
         return False;
      end if;

      for Pick in 1 .. State.Femme_Picks_Remaining loop
         Slot := Greedy_Femme_Slot (State, Sim_Mask, Sim_Eff_ABVs);
         exit when Slot = 0;
         Upcoming_Femme := Upcoming_Femme + Sim_Eff_ABVs (Slot);
         On_Slot_Consumed (Slot, State.Tray_Drinks, Sim_Base_ABVs, State.Tray_Count,
                           Extended (State), False, Sim_Chem, Coins, Splash);
         Upcoming_Player_Splash := Upcoming_Player_Splash
           + Integer'Max (0, Splash - Stopper_Splash_Reduction (State.Config.Relics));
         Sim_Mask := Sim_Mask or Bit (Slot);
         Refresh_Remaining_Effective_ABVs
           (Sim_Eff_ABVs, Sim_Base_ABVs, Sim_Chem.Ferment_Stacks, State.Tray_Count,
            Sim_Mask, Coin_Multiplier (State));
      end loop;

      return State.Player_Intox + Upcoming_Player_Splash < State.Player_Max
        and then Integer'Max (0, State.Femme_Intox + Upcoming_Femme) >= Threshold;
   end Predict_Femme_Defeat_Sealed;

   function Femme_Cheers_Cue (State : Match_State) return Interfaces.Unsigned_32 is
      Stage : constant Natural := Natural'Max (1, Natural'Min (5, State.Config.Story_Stage));
   begin
      if Stage = 4 or else (Stage = 5 and then State.Config.Round_Index mod 10 = 9) then
         return 514;
      elsif (Stage in 2 .. 3 and then State.Femme_Intox >= 27)
        or else (Stage = 5 and then State.Femme_Intox >= 36)
      then
         return 13;
      end if;
      return 6;
   end Femme_Cheers_Cue;

   procedure Pick_Player_Glass
     (State : in out Match_State; RNG : in out Random.RNG_State; Slot : Tray_Slot)
   is
      pragma Unreferenced (RNG);
      Value : Integer;
      Coins, Splash : Natural;
      Liver : Boolean := False;
      Buzz : Natural := 0;
      Drink : Drink_Id;
   begin
      if State.Phase /= Phase_Glass_Pick or else not Available (State, Slot)
        or else State.Player_Picks_Remaining = 0 then return; end if;
      Drink := State.Tray_Drinks (Slot);
      Value := State.Tray_Effective_ABVs (Slot);
      if State.Tray_Base_ABVs (Slot) >= 5 and then State.Player_Strong_Picks < Natural'Last then
         State.Player_Strong_Picks := State.Player_Strong_Picks + 1;
      end if;
      for Entry_Item of State.Hand loop
         if Entry_Item.Active then
            if Entry_Item.Card = Card_Demons_Liver then
               Liver := True; Value := Value - Entry_Item.Tier;
            elsif Entry_Item.Card = Card_Bad_Buzz then
               Buzz := Buzz + 1; Value := Value + Entry_Item.Tier;
            end if;
         end if;
      end loop;
      if State.Double_Fist_Halve and then Value > 0 then Value := Value / 2; end if;
      On_Slot_Consumed (Slot, State.Tray_Drinks, State.Tray_Base_ABVs, State.Tray_Count,
                        Extended (State), Liver, State.Chemistry, Coins, Splash);
      Add_Coins (State, Coins);
      Add_Intox (State.Femme_Intox, Integer'Max (0, Splash - Stopper_Splash_Reduction (State.Config.Relics)));
      if State.Terminal_Card_Played = Card_Pukey_Kiss and then Value > 0 then
         Add_Intox (State.Femme_Intox, Value + Kiss_Bonus_ABV (State.Config.Relics, Buzz) + Chalice_Reflection_Bonus (State.Config.Relics));
      else
         Add_Intox (State.Player_Intox, Value);
         if Value > 0 then
            State.Alcohol_Drunk := Interfaces.Unsigned_32'Min
              (Interfaces.Unsigned_32'Last - Interfaces.Unsigned_32 (Value), State.Alcohol_Drunk)
              + Interfaces.Unsigned_32 (Value);
         end if;
      end if;
      State.Last_Player_Weak_Drink := State.Tray_Base_ABVs (Slot) <= 1;
      State.Last_Player_ABV := Value;
      State.Round_Player_ABV := State.Round_Player_ABV + Value;
      State.Player_Drank_This_Turn := True;
      for I in State.Pending_Draws'Range loop
         if State.Pending_Draws (I) = Drink_None then State.Pending_Draws (I) := Drink; exit; end if;
      end loop;
      State.Tray_Consumed_Mask := State.Tray_Consumed_Mask or Bit (Slot);
      State.Player_Picks_Remaining := State.Player_Picks_Remaining - 1;
      Resolve_KO (State);
      Refresh_Warning (State);
      if State.Outcome = Outcome_Player_Overkill_Loss
        or else State.Outcome = Outcome_Self_Pollution
      then
         State.Active_Clip_Id := 33;
      elsif State.Outcome /= Outcome_Ongoing then
         State.Active_Clip_Id := 10;
      else
         State.Femme_Defeat_Sealed := Predict_Femme_Defeat_Sealed (State);
         State.Active_Clip_Id := (if State.Femme_Defeat_Sealed then 515 else Femme_Cheers_Cue (State));
      end if;
      if State.Outcome = Outcome_Ongoing and then State.Player_Picks_Remaining = 0 then
         State.Phase := Phase_Resolution_And_Rules;
      end if;
   end Pick_Player_Glass;

   procedure Step_Challenger_AI
     (State : in out Match_State; RNG : in out Random.RNG_State;
      Femme_Bluff : Bluff_Emote)
   is
      Acted : Boolean;
   begin
      if State.Rule_Draft_Pending then
         return;
      end if;

      case State.Phase is
         when Phase_Lineup_And_Change =>
            if State.Free_Changes_Left > 0
              and then (for all I in 1 .. State.Tray_Count =>
                          ABV (State.Lineup_Drinks (I), State.Femme_Intox) >= 5)
            then
               Change_Lineup (State, RNG, Acted);
               if Acted then return; end if;
            end if;
            Confirm_Shuffle (State, RNG);
         when Phase_Prep_Cards =>
            if (State.Config.Mutator_Mask and Mut_No_Peeks) = 0 then
               for I in 1 .. State.Tray_Count loop
                  if Available (State, I) and then (State.Tray_Peeked_Mask and Bit (I)) = 0 then
                     for H in 1 .. State.Hand_Count loop
                        if State.Hand (H).Card = Card_Check then
                           Play_Card (State, RNG, H, I, Acted);
                           if Acted then return; end if;
                        end if;
                     end loop;
                     exit;
                  end if;
               end loop;
            end if;
            Enter_Glass_Pick (State);
         when Phase_Glass_Pick =>
            declare
               Slot : Natural := 0;
               Best : Integer := Integer'First;
            begin
               for I in 1 .. State.Tray_Count loop
                  if Available (State, I) then
                     declare
                        Known_High : constant Boolean := (State.Tray_Peeked_Mask and Bit (I)) /= 0
                          and then State.Tray_Effective_ABVs (I) >= 5;
                        Score : constant Integer := (if Known_High then -2 else 0)
                          + (if I /= State.Hover_Slot then 0
                             elsif Femme_Bluff = Bluff_Excited_High_Abv then -1
                             elsif Femme_Bluff = Bluff_Bored_Low_Abv then 1
                             else 0);
                     begin
                        if Score > Best then
                           Best := Score;
                           Slot := I;
                        end if;
                     end;
                  end if;
               end loop;
               if Slot /= 0 then
                  Pick_Player_Glass (State, RNG, Slot);
               end if;
            end;
         when others => null;
      end case;
   end Step_Challenger_AI;

   procedure Install_Rule (State : in out Match_State; Rule : Rule_Id) is
   begin
      if Rule = Rule_None then return; end if;
      if State.Active_Rules (1) = Rule_None then State.Active_Rules (1) := Rule;
      else State.Active_Rules (2) := Rule; end if;
      if Rule = Rule_Astaquila then
         Apply_Astaquila (State);
      end if;
   end Install_Rule;

   function Femme_Drink_Cue
     (Stage : Positive; Round_Index, Intox : Natural; Strong, Defeat_Sealed : Boolean)
      return Interfaces.Unsigned_32
   is
      Stage_C : constant Natural := Natural'Max (1, Natural'Min (5, Stage));
   begin
      if Defeat_Sealed then
         return 260;
      elsif Stage_C = 4 or else (Stage_C = 5 and then Round_Index mod 10 = 9) then
         return (if Strong then 260 else 259);
      elsif (Stage_C in 2 .. 3 and then Intox >= 27)
        or else (Stage_C = 5 and then Intox >= 36)
      then
         return (if Strong then 258 else 257);
      end if;
      return (if Strong then 256 else 7);
   end Femme_Drink_Cue;

   function Femme_Drink_Cue (State : Match_State; Strong : Boolean)
                            return Interfaces.Unsigned_32 is
     (Femme_Drink_Cue (State.Config.Story_Stage, State.Config.Round_Index,
                       State.Femme_Pre_Drink_Intox, Strong, State.Femme_Defeat_Sealed));

   procedure Roll_Femme_Rules (State : in out Match_State; RNG : in out Random.RNG_State) is
      type Rule_Pair is record
         First, Second : Rule_Id;
         Min_Stage, Max_Stage : Positive;
         Half_Double : Boolean;
      end record;
      Combos : constant array (Positive range <>) of Rule_Pair :=
        [(Rule_Sudden_Death, Rule_Brain_Fog, 2, 2, False),
         (Rule_Double, Rule_Trick_Tax, 2, 2, False),
         (Rule_Sudden_Death, Rule_Chaos_Trick, 2, 2, False),
         (Rule_Sudden_Death, Rule_Double, 2, 2, False),
         (Rule_Water_Chaser, Rule_Trick_Tax, 2, 2, False),
         (Rule_Femmes_Blessing, Rule_Armageddon, 4, 6, False),
         (Rule_Femmes_Blessing, Rule_Astaquila, 4, 6, False),
         (Rule_Femmes_Blessing, Rule_Triple, 4, 6, False),
         (Rule_Hangover, Rule_Trick_Tax, 4, 6, False),
         (Rule_Hangover, Rule_Brain_Fog, 4, 6, False),
         (Rule_Hangover, Rule_Triple, 4, 6, False),
         (Rule_Triple, Rule_Limit, 3, 6, False),
         (Rule_Trick_Tax, Rule_Armageddon, 3, 6, False),
         (Rule_Last_Call, Rule_Trick_Tax, 3, 6, True),
         (Rule_Last_Call, Rule_Limit, 3, 6, True),
         (Rule_Last_Call, Rule_Brain_Fog, 3, 6, True),
         (Rule_Demons_Decree, Rule_Armageddon, 3, 6, False),
         (Rule_Demons_Decree, Rule_Astaquila, 3, 6, False),
         (Rule_Demons_Decree, Rule_Triple, 3, 6, False)];
      Level : constant Positive := Fam_Table_Level (State.Config.Story_Stage, State.Config.Round_Index);
      Combo_Chance : constant Natural :=
        (case Level is when 1 => 0, when 2 => 40, when 3 => 70, when others => 100);
      Random_Pair_Weight : constant Natural := 1;
      Weights : array (Combos'Range) of Natural := [others => 0];
      Total : Natural := 0;
      Roll : Natural;
      First, Second : Rule_Id := Rule_None;
   begin
      if not State.Locked_Permanent_Rule and then Combo_Chance > 0
        and then Random.Next_Percent (RNG, Random.Stream_Femme_AI) < Combo_Chance
      then
         for I in Combos'Range loop
            if Level in Combos (I).Min_Stage .. Combos (I).Max_Stage
              and then Rule_Weight (State, Combos (I).First) > 0
              and then Rule_Weight (State, Combos (I).Second) > 0
            then
               Weights (I) := (if Combos (I).Half_Double
                 and then State.Femme_Intox * 2 >= State.Femme_Max then 2 else 1);
               Total := Total + Weights (I);
            end if;
         end loop;
         Total := Total + Random_Pair_Weight;
         Roll := Random.Next_Range (RNG, Random.Stream_Femme_AI, 1, Total);
         if Roll <= Total - Random_Pair_Weight then
            for I in Combos'Range loop
               if Roll <= Weights (I) then
                  First := Combos (I).First;
                  Second := Combos (I).Second;
                  exit;
               end if;
               Roll := Roll - Weights (I);
            end loop;
         else
            First := Choose_Rule (State, RNG);
            Second := Choose_Rule (State, RNG, Exclude => First, Partner => First);
         end if;
         Install_Rule (State, First);
         Install_Rule (State, Second);
      else
         Install_Rule (State, Choose_Rule (State, RNG));
      end if;
   end Roll_Femme_Rules;

   procedure Step_Femme_Turn
     (State : in out Match_State; RNG : in out Random.RNG_State; Strong_Min : Positive := 4) is
      Pre_Intox : constant Natural := State.Femme_Intox;
      Slot : Tray_Slot;
      Coins, Splash : Natural;
      Value : Integer;
      Total : Integer := 0;
      Gauge_Add : Natural;
   begin
      if State.Phase /= Phase_Resolution_And_Rules or else State.Rule_Draft_Pending then return; end if;
      while State.Femme_Picks_Remaining > 0 and then Available_Count (State) > 0 loop
         if State.Pending_Femme_Slot /= 0 and then Available (State, State.Pending_Femme_Slot) then
            Slot := State.Pending_Femme_Slot;
         elsif State.Config.PvP_Femme_Controlled then
            return;
         else
            Slot := Choose_Femme_Slot (State);
         end if;
         State.Pending_Femme_Slot := 0;
         Value := State.Tray_Effective_ABVs (Slot);
         On_Slot_Consumed (Slot, State.Tray_Drinks, State.Tray_Base_ABVs, State.Tray_Count,
                           Extended (State), False, State.Chemistry, Coins, Splash);
         Add_Coins (State, Coins);
         Add_Intox (State.Player_Intox, Integer'Max (0, Splash - Stopper_Splash_Reduction (State.Config.Relics)));
         if Has_Rule (State, Rule_Demons_Decree) and then Value > 0 then
            Add_Intox (State.Femme_Intox, -Value);
         else
            Add_Intox (State.Femme_Intox, Value);
         end if;
         Total := Total + Value;
         State.Round_Femme_ABV := State.Round_Femme_ABV + Value;
         State.Femme_Pre_Drink_Intox := Pre_Intox;
         State.Femme_Drink_Strong := Total >= Strong_Min;
         State.Femme_Drink_Clip := Femme_Drink_Cue
           (State.Config.Story_Stage, State.Config.Round_Index, Pre_Intox,
            State.Femme_Drink_Strong, State.Femme_Defeat_Sealed);
         State.Femme_Drink_ABV := Total;
         State.Femme_Drink_Serial := State.Femme_Drink_Serial + 1;
         State.Active_Clip_Id := 0;
         State.Tray_Consumed_Mask := State.Tray_Consumed_Mask or Bit (Slot);
         State.Femme_Picks_Remaining := State.Femme_Picks_Remaining - 1;
         if State.Femme_Picks_Remaining > 0 then
            Refresh_Remaining_Effective_ABVs
              (State.Tray_Effective_ABVs, State.Tray_Base_ABVs, State.Chemistry.Ferment_Stacks,
               State.Tray_Count, State.Tray_Consumed_Mask, Coin_Multiplier (State));
         end if;
         Gauge_Add := (if Has_Rule (State, Rule_Triple) then 3 elsif Has_Rule (State, Rule_Double) then 2 else 1);
         Gauge_Add := Gauge_Add + (State.Gauge_Fraction + (if Value = 1 then Femme_Gauge_Bonus_Percent (State.Config.Seals) else 0)) / 100;
         State.Gauge_Fraction := (State.Gauge_Fraction + (if Value = 1 then Femme_Gauge_Bonus_Percent (State.Config.Seals) else 0)) mod 100;
         State.Rule_Gauge := Natural'Min (6, State.Rule_Gauge + Gauge_Add);
         Resolve_KO (State);
         if State.Outcome /= Outcome_Ongoing then
            State.Active_Clip_Id := (if State.Outcome = Outcome_Player_Overkill_Loss
                                     then 33 else 10);
            return;
         end if;
      end loop;
      if Has_Rule (State, Rule_Femmes_Blessing) and then State.Round_Player_ABV <= State.Round_Femme_ABV then
         State.Player_Max := Max_Cap_Value'Max (0, State.Player_Max - 10);
         if State.Player_Max = 0 then
            End_Match (State, Outcome_Self_Pollution);
            State.Active_Clip_Id := 33;
            return;
         end if;
      end if;
      if Mirror_Check_Available (State.Config.Seals, State.Femme_Intox, State.Femme_Max, State.Check_Mirror_Used) then
         State.Check_Mirror_Used := True;
         Peek_Another (State, RNG);
      end if;
      if not State.Locked_Permanent_Rule and then not Dual_Rules (State.Config)
        and then (State.Config.Mutator_Mask and Mut_Sudden_Overkill) = 0
        and then State.Config.Ascension_Level < 8
      then
         State.Active_Rules := [others => Rule_None];
      elsif State.Locked_Permanent_Rule and then not Dual_Rules (State.Config) then
         State.Active_Rules (2) := Rule_None;
      end if;
      State.Pre_Astaquila_Femme_Intox := -1;
      if State.Rule_Gauge >= 3 then
         State.Rule_Gauge := State.Rule_Gauge - 3;
         State.Candidate_Rules := [others => Rule_None];
         if State.Config.PvP_Femme_Controlled then
            for I in State.Candidate_Rules'Range loop
               State.Candidate_Rules (I) := Choose_Rule (State, RNG);
            end loop;
            if State.Candidate_Rules (1) /= Rule_None then
               State.Active_Clip_Id := 9;
               State.Rule_Draft_Pending := True;
            end if;
         elsif Dual_Rules (State.Config) then
            if not State.Locked_Permanent_Rule then
               State.Active_Rules (1) := Rule_None;
            end if;
            State.Active_Rules (2) := Rule_None;
            Fill_Rule_Slots (State, RNG);
            if State.Active_Rules (1) /= Rule_None or else State.Active_Rules (2) /= Rule_None then
               State.Rule_Roll_Serial := State.Rule_Roll_Serial + 1;
            end if;
            State.Active_Clip_Id := 9;
         else
            if not State.Locked_Permanent_Rule then
               State.Active_Rules := [others => Rule_None];
            end if;
            Roll_Femme_Rules (State, RNG);
            if State.Active_Rules (1) /= Rule_None or else State.Active_Rules (2) /= Rule_None then
               State.Rule_Roll_Serial := State.Rule_Roll_Serial + 1;
               State.Active_Clip_Id := 9;
            end if;
         end if;
      end if;
      declare I : Natural := 1; begin
         while I <= State.Hand_Count loop
            if State.Hand (I).Active and then Passive (State.Hand (I).Card) then
               if State.Hand (I).TTL <= 1 then Remove_Card (State, I);
               else State.Hand (I).TTL := State.Hand (I).TTL - 1; I := I + 1; end if;
            else I := I + 1; end if;
         end loop;
      end;
      On_Turn_End_Ferment (State.Tray_Consumed_Mask, State.Tray_Count, State.Turn_Number,
                           State.Config.Seals, Extended (State), State.Chemistry);
      Resolve_KO (State);
      if State.Outcome /= Outcome_Ongoing then
         State.Active_Clip_Id := (if State.Outcome = Outcome_Player_Overkill_Loss
                                  then 33 else 10);
         return;
      end if;
      if State.Turn_Number < Positive'Last then
         State.Turn_Number := State.Turn_Number + 1;
      end if;
      State.Terminal_Card_Played := Card_None;
      State.Terminal_Card_Tier := 0;
      State.Player_Drank_This_Turn := False;
      State.Last_Player_Weak_Drink := False;
      State.Changes_Used_This_Turn := 0;
      State.Free_Changes_Left := 1 + State.Config.Active_Cursed_Count + Boolean'Pos (State.Config.Intolerant_Soul);
      State.Double_Fist_Halve := False;
      State.Limit_Allowed_Card := Card_None;
      State.Tray_Peeked_Mask := 0;
      Reroll_Lineup (State, RNG);
      State.Phase := Phase_Lineup_And_Change;
      Refresh_Warning (State);
   end Step_Femme_Turn;

   function Rule_Swap_Cost (Rule : Rule_Id) return Coin_Balance is
     (case Rule is
         when Rule_Water_Chaser => 50,
         when Rule_Astaquila | Rule_Brain_Fog | Rule_Armageddon | Rule_Limit |
              Rule_Demons_Decree | Rule_Hangover | Rule_Trick_Tax => 200,
         when Rule_Femmes_Blessing | Rule_Last_Call => 300,
         when others => 100);

   function Current_Rule_Swap_Cost (State : Match_State; Rule_Slot : Rule_Slot_Index) return Coin_Balance is
      Base : constant Natural :=
        (if State.Locked_Permanent_Rule then
            (if State.Active_Rules (2) /= Rule_None then Rule_Swap_Cost (State.Active_Rules (2)) else 0)
         elsif State.Active_Rules (1) /= Rule_None and then State.Active_Rules (2) /= Rule_None
         then (if (State.Active_Rules (1) = Rule_Sudden_Death and then State.Active_Rules (2) = Rule_Chaos_Trick)
                   or else (State.Active_Rules (1) = Rule_Chaos_Trick and then State.Active_Rules (2) = Rule_Sudden_Death)
               then 210
               else (Rule_Swap_Cost (State.Active_Rules (1)) + Rule_Swap_Cost (State.Active_Rules (2))) * 7 / 10)
         elsif State.Active_Rules (Rule_Slot) /= Rule_None then Rule_Swap_Cost (State.Active_Rules (Rule_Slot))
         elsif State.Active_Rules (1) /= Rule_None then Rule_Swap_Cost (State.Active_Rules (1))
         elsif State.Active_Rules (2) /= Rule_None then Rule_Swap_Cost (State.Active_Rules (2))
         else 0);
   begin
      return Coin_Balance'Min (Coin_Balance'Last, Base);
   end Current_Rule_Swap_Cost;

   procedure Buy_Rule_Swap
     (State : in out Match_State; Rule_Slot : Rule_Slot_Index;
      RNG : in out Random.RNG_State; Swapped : out Boolean) is
      Cost : constant Coin_Balance := Current_Rule_Swap_Cost (State, Rule_Slot);
      Old_Rules : constant Rule_Slots := State.Active_Rules;
      Saved_Intox : constant Intox_Value := State.Femme_Intox;
      Saved_Pre : constant Integer := State.Pre_Astaquila_Femme_Intox;
      Reroll_Intox : Intox_Value := Saved_Intox;
      New_Rule : Rule_Id;

      function Same_Rules return Boolean is
        (State.Active_Rules = Old_Rules
         or else (State.Active_Rules (1) = Old_Rules (2)
                  and then State.Active_Rules (2) = Old_Rules (1)));
   begin
      Swapped := False;
      if State.Phase /= Phase_Lineup_And_Change or else State.Rule_Draft_Pending or else State.Coins < Cost then
         return;
      end if;
      if State.Locked_Permanent_Rule then
         if Rule_Slot /= 2 or else Old_Rules (2) = Rule_None then
            return;
         end if;
         if Old_Rules (2) = Rule_Astaquila and then Saved_Pre >= 0 then
            State.Femme_Intox := Saved_Pre;
         end if;
         State.Active_Rules (2) := Rule_None;
         New_Rule := Choose_Rule (State, RNG, Exclude => Old_Rules (2));
         if New_Rule = Rule_None then
            State.Active_Rules (2) := Old_Rules (2);
            State.Femme_Intox := Saved_Intox;
            return;
         end if;
         if Old_Rules (2) = Rule_Astaquila then
            State.Pre_Astaquila_Femme_Intox := -1;
         end if;
         State.Active_Rules (2) := New_Rule;
         if New_Rule = Rule_Astaquila then
            Apply_Astaquila (State);
         end if;
      else
         if Old_Rules = [Rule_None, Rule_None] then
            return;
         end if;
         if Has_Rule (State, Rule_Astaquila) and then Saved_Pre >= 0 then
            Reroll_Intox := Saved_Pre;
         end if;
         for Attempt in 1 .. 16 loop
            State.Active_Rules := [others => Rule_None];
            State.Pre_Astaquila_Femme_Intox := -1;
            State.Femme_Intox := Reroll_Intox;
            if Dual_Rules (State.Config) then
               Fill_Rule_Slots (State, RNG);
            else
               Roll_Femme_Rules (State, RNG);
            end if;
            exit when not Same_Rules;
         end loop;
         if Same_Rules then
            State.Active_Rules := [others => Rule_None];
            State.Pre_Astaquila_Femme_Intox := -1;
            State.Femme_Intox := Reroll_Intox;
            New_Rule := Choose_Rule (State, RNG, Exclude => Old_Rules (1));
            Install_Rule (State, New_Rule);
            if Dual_Rules (State.Config) then
               Fill_Rule_Slots (State, RNG);
            end if;
         end if;
         if State.Active_Rules = [Rule_None, Rule_None] or else Same_Rules
           or else (Dual_Rules (State.Config)
                    and then (State.Active_Rules (1) = Rule_None or else State.Active_Rules (2) = Rule_None))
         then
            State.Active_Rules := Old_Rules;
            State.Femme_Intox := Saved_Intox;
            State.Pre_Astaquila_Femme_Intox := Saved_Pre;
            return;
         end if;
      end if;
      State.Coins := State.Coins - Cost;
      if (for some R of Old_Rules => Is_Bottle_Rule (R))
        or else (for some R of State.Active_Rules => Is_Bottle_Rule (R))
      then
         State.Chemistry := (others => <>);
         Reroll_Lineup (State, RNG);
      end if;
      Swapped := True;
      State.Active_Clip_Id := 9;
   end Buy_Rule_Swap;

   procedure Bribe_Skip_Round (State : in out Match_State; Tier : Bribe_Tier; OK : out Boolean) is
      Cost : constant Natural := 400 * Tier;
   begin
      OK := False;
      if State.Config.Story_Stage /= 5 or else State.Phase = Phase_Match_Over or else State.Coins < Cost then return; end if;
      State.Coins := State.Coins - Cost;
      End_Match (State, Outcome_Player_Win);
      OK := True;
   end Bribe_Skip_Round;

   procedure Apply_PvP_Rule_Choice
     (State : in out Match_State; Candidate_Idx : Rule_Candidate_Index;
      RNG : in out OpenReflux.RNG.RNG_State; OK : out Boolean) is
   begin
      OK := False;
      if not State.Config.PvP_Femme_Controlled or else not State.Rule_Draft_Pending
        or else State.Candidate_Rules (Candidate_Idx) = Rule_None then return; end if;
      Install_Rule (State, State.Candidate_Rules (Candidate_Idx));
      declare
         Picked : constant Rule_Id := State.Candidate_Rules (Candidate_Idx);
      begin
         State.Candidate_Rules := [others => Rule_None];
         if Is_Bottle_Rule (Picked) then
            State.Chemistry := (others => <>);
            Reroll_Lineup (State, RNG);
         end if;
      end;
      State.Rule_Draft_Pending := False;
      OK := True;
   end Apply_PvP_Rule_Choice;

   procedure Apply_PvP_Glass_Choice
     (State : in out Match_State; Slot : Tray_Slot; OK : out Boolean) is
   begin
      OK := False;
      if not State.Config.PvP_Femme_Controlled or else State.Phase /= Phase_Resolution_And_Rules
        or else State.Rule_Draft_Pending or else State.Femme_Picks_Remaining = 0
        or else State.Pending_Femme_Slot /= 0 or else not Available (State, Slot) then return; end if;
      State.Pending_Femme_Slot := Slot;
      OK := True;
   end Apply_PvP_Glass_Choice;
end OpenReflux.Match;
