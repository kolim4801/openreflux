with Interfaces;
with OpenReflux.RNG;
with OpenReflux.Seals;

package OpenReflux.Match is
   type Match_Outcome is
     (Outcome_Ongoing, Outcome_Player_Win, Outcome_Player_Overkill_Win,
      Outcome_Player_Loss, Outcome_Player_Overkill_Loss, Outcome_Self_Pollution, Outcome_Draw);

   type Hand_Slot_Entry is record
      Card   : Card_Id := Card_None;
      Tier   : Card_Tier := 0;
      TTL    : Natural range 0 .. 4 := 0;
      Active : Boolean := False;
   end record;

   type Match_Config is record
      Mode                 : Ruleset_Mode;
      Story_Stage          : Positive range 1 .. 6;
      Round_Index          : Natural range 0 .. 98;
      Difficulty           : Difficulty_Mode;
      Player_Base_Max      : Max_Cap_Value;
      Active_Candles       : Candle_Count;
      Active_Lost_Tier     : Natural range 0 .. 3;
      Active_Cursed_Count  : Natural range 0 .. 3;
      Coins                : Coin_Balance;
      One_Drink_Buff       : Boolean;
      Fragment_Seen        : Boolean;
      Sin_Unlocked_Mask    : Interfaces.Unsigned_8;
      Sin_V_Boost_Mask     : Interfaces.Unsigned_8;
      Soul_Trick_Ranks     : Card_Level_Array := [others => 0];
      Intolerant_Soul      : Boolean;
      Max_Hand_Size        : Hand_Slot;
      Seals                : OpenReflux.Seals.Seal_Mask;
      Relics               : OpenReflux.Seals.Relic_State;
      Party_Count          : Positive range 1 .. 4;
      PvP_Femme_Controlled : Boolean;
      Starting_Cards       : Natural range 0 .. 2 := 0;
      Next_Round_Blessed   : Boolean := False;
      Next_Round_Drunkard  : Boolean := False;
      Next_Round_Miser     : Boolean := False;
      Ai_Personality      : Natural range 0 .. 3 := 0; --  Classic, Calculating, Chaotic, Mind-Gamer
      Ascension_Level     : Natural range 0 .. 10 := 0;
      Mutator_Mask        : Interfaces.Unsigned_16 := 0;
      Reverse_Boss_Mode   : Boolean := False;
      Dual_Rules_Always   : Boolean := False;
      Endless_Mode        : Boolean := False;
      Endless_Round       : Natural := 0;
      Puzzle_Legacy_Tax    : Boolean := False;
   end record;

   subtype Rule_Slot_Index is Positive range 1 .. 2;
   subtype Rule_Candidate_Index is Positive range 1 .. 3;
   subtype Bribe_Tier is Positive range 1 .. 2;
   type Match_Hand is array (Hand_Slot) of Hand_Slot_Entry;
   type Rule_Slots is array (Rule_Slot_Index) of Rule_Id;
   type Rule_Candidates is array (Rule_Candidate_Index) of Rule_Id;
   type Draw_Slots is array (1 .. 2) of Drink_Id;

   type Match_State is record
      Config                     : Match_Config;
      Phase                      : Match_Phase := Phase_Lineup_And_Change;
      Outcome                    : Match_Outcome := Outcome_Ongoing;
      Turn_Number                : Positive := 1;
      Player_Intox               : Intox_Value := 0;
      Player_Max                 : Max_Cap_Value := 0;
      Femme_Intox                : Intox_Value := 0;
      Pre_Astaquila_Femme_Intox  : Integer range -1 .. Intox_Value'Last := -1;
      Femme_Max                  : Max_Cap_Value := 0;
      Coins                      : Coin_Balance := 0;
      Tray_Count                 : Tray_Slot := 3;
      Tray_Drinks                : OpenReflux.Seals.Tray_Drink_Array := [others => Drink_None];
      Tray_Base_ABVs             : OpenReflux.Seals.Tray_ABV_Array := [others => 0];
      Tray_Effective_ABVs        : OpenReflux.Seals.Tray_ABV_Array := [others => 0];
      Tray_Peeked_Mask           : Interfaces.Unsigned_8 := 0;
      Tray_Consumed_Mask         : Interfaces.Unsigned_8 := 0;
      Lineup_Drinks              : OpenReflux.Seals.Tray_Drink_Array := [others => Drink_None];
      Chemistry                  : OpenReflux.Seals.Tray_Chemistry_State;
      Bag                        : OpenReflux.RNG.Card_Bag_State;
      Bottle_Pity                : OpenReflux.RNG.Bottle_Pity_State;
      Hand                       : Match_Hand;
      Hand_Count                 : Natural range 0 .. 10 := 0;
      Active_Rules               : Rule_Slots := [others => Rule_None];
      Rule_Roll_Serial           : Natural := 0;
      Locked_Permanent_Rule      : Boolean := False;
      Rule_Gauge                 : Natural range 0 .. 6 := 0;
      Rule_Draft_Pending         : Boolean := False;
      Candidate_Rules            : Rule_Candidates := [others => Rule_None];
      Changes_Used_This_Turn     : Natural := 0;
      Free_Changes_Left          : Natural range 0 .. 5 := 0;
      Cool_Off_Count_This_Match  : Natural := 0;
      Pukey_Kiss_Used             : Boolean := False;
      Terminal_Card_Played       : Card_Id := Card_None;
      Terminal_Card_Tier         : Card_Tier := 0;
      Player_Picks_Remaining     : Natural range 0 .. 2 := 1;
      Femme_Picks_Remaining      : Natural range 0 .. 2 := 1;
      Rim_Glow_Warn              : Boolean := False;
      Active_Clip_Id             : Interfaces.Unsigned_32 := 0;
      Femme_Defeat_Sealed        : Boolean := False;
      Femme_Pre_Drink_Intox      : Natural := 0;
      Femme_Drink_Strong         : Boolean := False;
      Femme_Drink_Clip            : Interfaces.Unsigned_32 := 0;
      Femme_Drink_Serial          : Interfaces.Unsigned_32 := 0;
      Femme_Drink_ABV             : Integer := 0;
      Hover_Slot                 : Tray_Slot := Tray_Slot'First;
      Last_Player_Weak_Drink     : Boolean := False;
      Check_Mirror_Used          : Boolean := False;

      Pending_Draws              : Draw_Slots := [others => Drink_None];
      Pending_Femme_Slot         : Natural range 0 .. Tray_Slot'Last := 0;
      Gauge_Fraction             : Natural range 0 .. 99 := 0;
      Player_Drank_This_Turn      : Boolean := False;
      Last_Player_ABV            : Integer := 0;
      Round_Player_ABV           : Integer := 0;
      Alcohol_Drunk              : Interfaces.Unsigned_32 := 0;
      Round_Femme_ABV            : Integer := 0;
      Card_Played_This_Turn      : Boolean := False;
      Doping_Tier                : Card_Tier := 0;
      Limit_Allowed_Card         : Card_Id := Card_None;
      Double_Fist_Halve          : Boolean := False;
      Bonus_Checks_Pending       : Natural range 0 .. 3 := 0;
      Pukey_Kiss_Post_Checks     : Integer range -1 .. 3 := -1;
      Last_Coin_Flip_Water       : Boolean := False;
      Iron_Stomach_Ready         : Boolean := False;
      Player_Card_Plays          : Natural := 0;
      Player_Strong_Picks        : Natural := 0;
      AI_Tell_Emote              : Bluff_Emote := Bluff_None;
   end record;

   procedure Begin_Match
     (State : out Match_State; Cfg : Match_Config; RNG : in out OpenReflux.RNG.RNG_State);
   procedure Challenge_Bonus_Stats
     (State : Match_State; Base, Specials, Mult_X10, Bonus : out Natural);
   function Current_Change_Cost (State : Match_State) return Coin_Balance;
   function Fam_Table_Level (Stage : Positive; Round_Index : Natural) return Positive;
   function Current_Trick_Tax (State : Match_State) return Natural;
   function Current_Rule_Swap_Cost
     (State : Match_State; Rule_Slot : Rule_Slot_Index) return Coin_Balance;
   procedure Change_Lineup
     (State : in out Match_State; RNG : in out OpenReflux.RNG.RNG_State; Paid_OK : out Boolean);
   procedure Confirm_Shuffle
     (State : in out Match_State; RNG : in out OpenReflux.RNG.RNG_State);
   procedure Play_Card
     (State : in out Match_State; RNG : in out OpenReflux.RNG.RNG_State;
      Slot : Hand_Slot; Target_Tray : Tray_Slot; Played : out Boolean);
   procedure Enter_Glass_Pick (State : in out Match_State);
   function Femme_Cheers_Cue (State : Match_State) return Interfaces.Unsigned_32;
   function Predict_Femme_Defeat_Sealed (State : Match_State) return Boolean;
   function Femme_Drink_Cue
     (Stage : Positive; Round_Index, Intox : Natural; Strong, Defeat_Sealed : Boolean)
      return Interfaces.Unsigned_32;
   function Femme_Drink_Cue (State : Match_State; Strong : Boolean)
                            return Interfaces.Unsigned_32;
   procedure Pick_Player_Glass
     (State : in out Match_State; RNG : in out OpenReflux.RNG.RNG_State; Slot : Tray_Slot);
   procedure Step_Femme_Turn
     (State : in out Match_State; RNG : in out OpenReflux.RNG.RNG_State;
      Strong_Min : Positive := 4);
   procedure Update_AI_Tell
     (State : in out Match_State; RNG : in out OpenReflux.RNG.RNG_State);
   procedure Step_Challenger_AI
     (State : in out Match_State; RNG : in out OpenReflux.RNG.RNG_State;
      Femme_Bluff : Bluff_Emote);
   procedure Buy_Rule_Swap
     (State : in out Match_State; Rule_Slot : Rule_Slot_Index;
      RNG : in out OpenReflux.RNG.RNG_State; Swapped : out Boolean);
   procedure Bribe_Skip_Round
     (State : in out Match_State; Tier : Bribe_Tier; OK : out Boolean);
   procedure Apply_PvP_Rule_Choice
     (State : in out Match_State; Candidate_Idx : Rule_Candidate_Index;
      RNG : in out OpenReflux.RNG.RNG_State; OK : out Boolean);
   -- Queue a choice for Step_Femme_Turn, which applies it with the match RNG.
   procedure Apply_PvP_Glass_Choice
     (State : in out Match_State; Slot : Tray_Slot; OK : out Boolean);
end OpenReflux.Match;
