package body OpenReflux.Puzzles is
   use Match;
   use Seals;

   --  Replay notation: H is the current hand slot; -> gives Target_Tray.
   --  Enter_Glass_Pick before the first pick unless a terminal card enters it.
   --  Femme means Step_Femme_Turn. P is the player's resulting intoxication.
   Definitions : constant array (Puzzle_Index) of Puzzle_Def :=
     [
      --  Warmup
      --  Pick 2; Femme 1 adds 5, reaching 20.
      1 =>
        (Title => "Water Chaser                        ", Title_Len => 12,
         Hint => "Take water and leave Hellquila for Femme.                       ",
         Hint_Len => 41, Player_Intox => 18, Player_Max => 20,
         Femme_Intox => 15, Femme_Max => 20,
         Tray_Drinks => [Drink_Hellquila, Drink_Water,
                         Drink_Hellmouth, others => Drink_None],
         Tray_Peeked_Mask => 7,
         others => <>),

      --  Pick 1; Femme 2 adds 9, reaching 22.
      2 =>
        (Title => "Leave the Nine                      ", Title_Len => 14,
         Hint => "Leave Hellspirytus on the tray.                                 ",
         Hint_Len => 31, Player_Intox => 14, Player_Max => 15,
         Femme_Intox => 13, Femme_Max => 22,
         Tray_Drinks => [Drink_Water, Drink_Hellspirytus,
                         Drink_Water, others => Drink_None],
         Tray_Peeked_Mask => 7,
         others => <>),

      --  Pick 2; two volatile edges splash 4 to Femme, reaching 22.
      3 =>
        (Title => "Splash Between Two                  ", Title_Len => 18,
         Hint => "Drink the center glass to splash both ways.                     ",
         Hint_Len => 43, Player_Intox => 12, Player_Max => 20,
         Femme_Intox => 18, Femme_Max => 22,
         Tray_Drinks => [Drink_Hellmouth, Drink_Hellquila,
                         Drink_Hellmouth, others => Drink_None],
         Tray_Peeked_Mask => 7,
         others => <>),

      --  Pick 1 (+2); Femme 3 adds 10, reaching 30.
      4 =>
        (Title => "Double Measure                      ", Title_Len => 14,
         Hint => "The weak glass is safe even when doubled.                       ",
         Hint_Len => 41, Player_Intox => 12, Player_Max => 15,
         Femme_Intox => 20, Femme_Max => 30,
         Tray_Drinks => [Drink_Hellmouth, Drink_Water,
                         Drink_Hellquila, others => Drink_None],
         Tray_Peeked_Mask => 7,
         Rule1 => Rule_Double,
         others => <>),

      --  H1 Check T1 -> 2; pick 2; Femme 1 adds 9, reaching 28.
      5 =>
        (Title => "Read the Middle                     ", Title_Len => 15,
         Hint => "Check the covered glass to find safe water.                     ",
         Hint_Len => 43, Player_Intox => 13, Player_Max => 16,
         Femme_Intox => 19, Femme_Max => 28,
         Tray_Drinks => [Drink_Hellspirytus, Drink_Water,
                         Drink_Hellmouth, others => Drink_None],
         Tray_Peeked_Mask => 5,
         Hand => [(Card_Check, 1, 0),
                  others => (others => <>)],
         Hand_Count => 1,
         others => <>),

      --  H1 Blessing T1 -> 2 (10); pick 1; Femme 2 reaches 20.
      6 =>
        (Title => "Bless and Pass                      ", Title_Len => 14,
         Hint => "Bless Hellquila and leave it for Femme.                         ",
         Hint_Len => 39, Player_Intox => 10, Player_Max => 16,
         Femme_Intox => 10, Femme_Max => 20,
         Tray_Drinks => [Drink_Water, Drink_Hellquila,
                         Drink_Water, others => Drink_None],
         Tray_Peeked_Mask => 7,
         Hand => [(Card_Demons_Blessing, 1, 0),
                  others => (others => <>)],
         Hand_Count => 1,
         others => <>),

      --  Tactician
      --  H1 Breakthrough T1 -> 1; Femme 3 adds 9, reaching 23 (P17).
      7 =>
        (Title => "Skip the Sip                        ", Title_Len => 12,
         Hint => "Use Breakthrough to pass the turn without drinking.             ",
         Hint_Len => 51, Player_Intox => 15, Player_Max => 20,
         Femme_Intox => 14, Femme_Max => 23,
         Tray_Drinks => [Drink_Hellquila, Drink_Hellquila,
                         Drink_Hellspirytus, others => Drink_None],
         Tray_Peeked_Mask => 7,
         Hand => [(Card_Breakthrough, 1, 0),
                  others => (others => <>)],
         Hand_Count => 1,
         Story_Stage => 2,
         others => <>),

      --  H1 Cool Off T1 -> 1; pick 2 (P16/17); splash 4 reaches 25.
      8 =>
        (Title => "Cool Enough to Splash               ", Title_Len => 21,
         Hint => "Cool Off, then take the glass with two volatile edges.          ",
         Hint_Len => 54, Player_Intox => 15, Player_Max => 20,
         Femme_Intox => 21, Femme_Max => 25,
         Tray_Drinks => [Drink_Hellquila, Drink_Hellspirytus,
                         Drink_Hellquila, others => Drink_None],
         Tray_Peeked_Mask => 7,
         Hand => [(Card_Cool_Off, 1, 0),
                  others => (others => <>)],
         Hand_Count => 1,
         Story_Stage => 2,
         others => <>),

      --  H1 Doping T1 -> 1; pick 2 (+4); Femme 1 reaches 18.
      9 =>
        (Title => "Liver Insurance                     ", Title_Len => 15,
         Hint => "Doping makes one Hellquila survivable.                          ",
         Hint_Len => 38, Player_Intox => 14, Player_Max => 19,
         Femme_Intox => 13, Femme_Max => 18,
         Tray_Drinks => [Drink_Hellquila, Drink_Hellquila,
                         Drink_Hellquila, others => Drink_None],
         Tray_Peeked_Mask => 7,
         Hand => [(Card_Doping, 1, 0),
                  others => (others => <>)],
         Hand_Count => 1,
         Story_Stage => 2,
         others => <>),

      --  H1 Double Fist T1 -> 1; pick 1 then 3; splash 2+2 reaches 20.
      10 =>
        (Title => "Two Sips, Two Splashes              ", Title_Len => 22,
         Hint => "Double Fist lets you splash from both ends.                     ",
         Hint_Len => 43, Player_Intox => 11, Player_Max => 22,
         Femme_Intox => 16, Femme_Max => 20,
         Tray_Drinks => [Drink_Hellquila, Drink_Hellmouth,
                         Drink_Hellquila, others => Drink_None],
         Tray_Peeked_Mask => 7,
         Hand => [(Card_Double_Fist, 1, 0),
                  others => (others => <>)],
         Hand_Count => 1,
         Story_Stage => 2,
         others => <>),

      --  Pick 3; Femme 2 adds 15, reaching 30.
      11 =>
        (Title => "Triple Pour                         ", Title_Len => 11,
         Hint => "Stay on water while Femme takes the triple pour.                ",
         Hint_Len => 48, Player_Intox => 20, Player_Max => 23,
         Femme_Intox => 15, Femme_Max => 30,
         Tray_Drinks => [Drink_Water, Drink_Hellquila,
                         Drink_Water, others => Drink_None],
         Tray_Peeked_Mask => 7,
         Rule1 => Rule_Triple,
         Story_Stage => 2,
         others => <>),

      --  H1 Pukey Kiss T1 -> 2; pick 2; reflection adds 9 to reach 30.
      12 =>
        (Title => "Return to Sender                    ", Title_Len => 16,
         Hint => "Reflect the nine-point pour with Pukey Kiss.                    ",
         Hint_Len => 44, Player_Intox => 16, Player_Max => 20,
         Femme_Intox => 21, Femme_Max => 30,
         Tray_Drinks => [Drink_Water, Drink_Hellspirytus,
                         Drink_Water, others => Drink_None],
         Tray_Peeked_Mask => 7,
         Hand => [(Card_Pukey_Kiss, 1, 0),
                  others => (others => <>)],
         Hand_Count => 1,
         Story_Stage => 2,
         others => <>),

      --  High-Proof
      --  H1 Blessing T2 -> 2 (30, tax 20); pick 1; Femme 2 reaches 36.
      13 =>
        (Title => "Twenty Coin Toll                    ", Title_Len => 16,
         Hint => "Budget 20 coins to bless the doubled Hellquila.                 ",
         Hint_Len => 47, Player_Intox => 22, Player_Max => 25,
         Femme_Intox => 6, Femme_Max => 36,
         Coins => 20,
         Tray_Drinks => [Drink_Water, Drink_Hellquila,
                         Drink_Water, others => Drink_None],
         Tray_Peeked_Mask => 7,
         Hand => [(Card_Demons_Blessing, 2, 0),
                  others => (others => <>)],
         Hand_Count => 1,
         Rule1 => Rule_Double, Rule2 => Rule_Trick_Tax,
         Story_Stage => 3,
         others => <>),

      --  H1 Breakthrough T3 -> 1; Femme 3 adds 9 (P47), reaching 32.
      14 =>
        (Title => "Break Through the Fog               ", Title_Len => 21,
         Hint => "Pass the turn and let Ember Stopper cut the splash.             ",
         Hint_Len => 51, Player_Intox => 46, Player_Max => 48,
         Femme_Intox => 23, Femme_Max => 32,
         Tray_Drinks => [Drink_Hellquila, Drink_Hellquila,
                         Drink_Hellspirytus, others => Drink_None],
         Tray_Peeked_Mask => 7,
         Hand => [(Card_Breakthrough, 3, 0),
                  others => (others => <>)],
         Hand_Count => 1,
         Rule1 => Rule_Brain_Fog,
         Relics => [Ember_Stopper, others => Relic_None],
         Story_Stage => 3,
         others => <>),

      --  Pick 1; Femme 3 adds 14, reaching 42.
      15 =>
        (Title => "Half Her Intox                      ", Title_Len => 14,
         Hint => "Leave Astaquila for Femme once it is worth fourteen.            ",
         Hint_Len => 52, Player_Intox => 20, Player_Max => 25,
         Femme_Intox => 28, Femme_Max => 42,
         Tray_Drinks => [Drink_Water, Drink_Water,
                         Drink_Astaquila, others => Drink_None],
         Tray_Peeked_Mask => 7,
         Rule1 => Rule_Astaquila,
         Story_Stage => 3,
         others => <>),

      --  Pick 2; Iron Stomach changes P27 to P26; Femme 1 reaches 29.
      16 =>
        (Title => "One Last Save                       ", Title_Len => 13,
         Hint => "Use Iron Stomach to survive your own Hellquila.                 ",
         Hint_Len => 47, Player_Intox => 22, Player_Max => 27,
         Femme_Intox => 24, Femme_Max => 29,
         Tray_Drinks => [Drink_Hellquila, Drink_Hellquila,
                         Drink_Hellquila, others => Drink_None],
         Tray_Peeked_Mask => 7,
         Relics => [Iron_Stomach, others => Relic_None],
         Story_Stage => 3,
         others => <>),

      --  Pick 1; Femme 2 adds 18, reaching the Last Call threshold of 40.
      17 =>
        (Title => "Exactly Last Call                   ", Title_Len => 17,
         Hint => "The doubled nine clears the overkill threshold exactly.         ",
         Hint_Len => 55, Player_Intox => 25, Player_Max => 29,
         Femme_Intox => 22, Femme_Max => 30,
         Tray_Drinks => [Drink_Water, Drink_Hellspirytus,
                         Drink_Water, others => Drink_None],
         Tray_Peeked_Mask => 7,
         Rule1 => Rule_Double, Rule2 => Rule_Last_Call,
         Story_Stage => 3,
         others => <>),

      --  H1 Pukey Kiss T2 -> 1; pick 1; 5+1 reflected reaches 30.
      18 =>
        (Title => "Chalice Against the Decree          ", Title_Len => 26,
         Hint => "Kiss the Hellquila and let the chalice add the last point.      ",
         Hint_Len => 58, Player_Intox => 25, Player_Max => 28,
         Femme_Intox => 24, Femme_Max => 30,
         Tray_Drinks => [Drink_Hellquila, Drink_Water,
                         Drink_Water, others => Drink_None],
         Tray_Peeked_Mask => 7,
         Hand => [(Card_Pukey_Kiss, 2, 0),
                  others => (others => <>)],
         Hand_Count => 1,
         Rule1 => Rule_Demons_Decree,
         Relics => [Echoing_Chalice, others => Relic_None],
         Story_Stage => 3,
         others => <>),

      --  Grandmaster
      --  H1 Pukey Kiss T4 -> 2; pick 2; 9+5+6+1 reflected and 4 splash
      --  reach 50 for Last Call.
      19 =>
        (Title => "Last Call Kiss                      ", Title_Len => 14,
         Hint => "Reflect the center pour with both Buzz stacks and splash.       ",
         Hint_Len => 57, Player_Intox => 34, Player_Max => 35,
         Femme_Intox => 25, Femme_Max => 40,
         Tray_Drinks => [Drink_Hellmouth, Drink_Hellspirytus,
                         Drink_Hellmouth, others => Drink_None],
         Tray_Peeked_Mask => 7,
         Hand => [(Card_Pukey_Kiss, 4, 0),
                  (Card_Bad_Buzz, 2, 3),
                  (Card_Bad_Buzz, 3, 3),
                  others => (others => <>)],
         Hand_Count => 3,
         Rule1 => Rule_Demons_Decree, Rule2 => Rule_Last_Call,
         Relics => [Alchemists_Coaster, Echoing_Chalice, others => Relic_None],
         Story_Stage => 4,
         others => <>),

      --  H1 Cool Off T4 -> 1 (tax +1, refund 20); H1 Blessing T2 -> 2
      --  (tax 10); pick 1 (splash 2); Femme 2 adds 27 (P58), reaching 54.
      20 =>
        (Title => "Cold Cash                           ", Title_Len => 9,
         Hint => "Cool Off for a refund, then spend it to bless the nine.         ",
         Hint_Len => 55, Player_Intox => 58, Player_Max => 62,
         Femme_Intox => 25, Femme_Max => 54,
         Tray_Drinks => [Drink_Hellquila, Drink_Hellspirytus,
                         Drink_Hellquila, others => Drink_None],
         Tray_Peeked_Mask => 7,
         Hand => [(Card_Cool_Off, 4, 0),
                  (Card_Demons_Blessing, 2, 0),
                  others => (others => <>)],
         Hand_Count => 2,
         Rule1 => Rule_Brain_Fog, Rule2 => Rule_Trick_Tax,
         Relics => [Stygian_Ice_Pick, others => Relic_None],
         Story_Stage => 4,
         others => <>),

      --  H1 Blessing T2 -> 3 (72 x 3 capped at 99); pick 1; Femme 3 reaches 123.
      21 =>
        (Title => "Ninety-Nine Proof                   ", Title_Len => 17,
         Hint => "Stack Double, Triple and a blessing on Astaquila.               ",
         Hint_Len => 49, Player_Intox => 22, Player_Max => 29,
         Femme_Intox => 24, Femme_Max => 123,
         Tray_Drinks => [Drink_Water, Drink_Water,
                         Drink_Astaquila, others => Drink_None],
         Tray_Peeked_Mask => 7,
         Hand => [(Card_Demons_Blessing, 2, 0),
                  others => (others => <>)],
         Hand_Count => 1,
         Rule1 => Rule_Double, Rule2 => Rule_Triple,
         Story_Stage => 4,
         others => <>),

      --  H1 Doping T3 -> 1 (tax 20, Liver TTL 3); pick 1 (+7, no splash);
      --  Femme 2 adds 18 and splashes 4 minus 1 (P35), reaching 32.
      22 =>
        (Title => "Stopper and Liver                   ", Title_Len => 17,
         Hint => "Doping cuts your sip; the stopper cuts Femme's splash.          ",
         Hint_Len => 54, Player_Intox => 25, Player_Max => 36,
         Femme_Intox => 14, Femme_Max => 32,
         Coins => 20,
         Tray_Count => 5,
         Tray_Drinks => [Drink_Hellquila, Drink_Hellspirytus, Drink_Hellquila,
                         Drink_Hellspirytus, Drink_Hellquila],
         Tray_Peeked_Mask => 31,
         Hand => [(Card_Doping, 3, 0),
                  others => (others => <>)],
         Hand_Count => 1,
         Rule1 => Rule_Double, Rule2 => Rule_Trick_Tax,
         Relics => [Broken_Hourglass, Ember_Stopper, others => Relic_None],
         Story_Stage => 4,
         others => <>),

      --  H1 Blessing T4 -> 4 (45); H1 Breakthrough T4 -> 2;
      --  Femme 4 adds 45 and splashes 4 minus 1 (P69), reaching 66.
      23 =>
        (Title => "Last Call Through the Fog           ", Title_Len => 25,
         Hint => "Bless the second nine, then discard the first and pass.         ",
         Hint_Len => 55, Player_Intox => 66, Player_Max => 70,
         Femme_Intox => 21, Femme_Max => 56,
         Tray_Count => 5,
         Tray_Drinks => [Drink_Hellquila, Drink_Hellspirytus, Drink_Hellquila,
                         Drink_Hellspirytus, Drink_Hellquila],
         Tray_Peeked_Mask => 31,
         Hand => [(Card_Demons_Blessing, 4, 0),
                  (Card_Breakthrough, 4, 0),
                  others => (others => <>)],
         Hand_Count => 2,
         Rule1 => Rule_Brain_Fog, Rule2 => Rule_Last_Call,
         Relics => [Ember_Stopper, others => Relic_None],
         Story_Stage => 4,
         others => <>),

      --  H1 Check T1 -> 3 (P37); H1 Pukey Kiss T3 -> 3 (P38);
      --  pick 3; 20+4+3 reflected and 4 splash reach 71.
      24 =>
        (Title => "Tax to the Threshold                ", Title_Len => 20,
         Hint => "An unpaid Check tax unlocks Pukey Kiss on Astaquila.            ",
         Hint_Len => 52, Player_Intox => 36, Player_Max => 39,
         Femme_Intox => 40, Femme_Max => 71,
         Tray_Count => 5,
         Tray_Drinks => [Drink_Water, Drink_Hellmouth, Drink_Astaquila,
                         Drink_Hellmouth, Drink_Water],
         Tray_Peeked_Mask => 27,
         Hand => [(Card_Check, 1, 0),
                  (Card_Pukey_Kiss, 3, 0),
                  (Card_Bad_Buzz, 4, 3),
                  others => (others => <>)],
         Hand_Count => 3,
         Rule1 => Rule_Trick_Tax, Rule2 => Rule_Demons_Decree,
         Relics => [Alchemists_Coaster, others => Relic_None],
         Story_Stage => 4,
         others => <>)];

   function Puzzle_Title (Idx : Puzzle_Index) return Title_Buf is
     (Definitions (Idx).Title);

   function Puzzle_Hint (Idx : Puzzle_Index) return Text_Buf is
     (Definitions (Idx).Hint);

   function Puzzle_Title_Length (Idx : Puzzle_Index) return Natural is
     (Definitions (Idx).Title_Len);

   function Puzzle_Hint_Length (Idx : Puzzle_Index) return Natural is
     (Definitions (Idx).Hint_Len);

   function Puzzle_Tier (Idx : Puzzle_Index) return Positive is
     (1 + (Idx - Puzzle_Index'First) / 6);

   function Puzzle_Turn_Limit (Idx : Puzzle_Index) return Positive is
     (Definitions (Idx).Turn_Limit);

   function Base_ABV (Drink : Drink_Id; Femme_Intox : Intox_Value)
      return ABV_Value is
     (case Drink is
         when Drink_None => 0,
         when Drink_Hellmouth | Drink_Lucifabsinthe | Drink_Belphemead |
              Drink_Asmoretto => 1,
         when Drink_Hellquila | Drink_Satavodka | Drink_Mammotreau |
              Drink_Leviavit | Drink_Beelzebourbon => 5,
         when Drink_Water => -3,
         when Drink_Hellspirytus => 9,
         when Drink_Astaquila => ABV_Value'Min (99, Femme_Intox / 2));

   procedure Load_Puzzle
     (Idx   : Puzzle_Index;
      State : out Match.Match_State;
      RNG   : in out OpenReflux.RNG.RNG_State)
   is
      pragma Unreferenced (RNG);
      Def : Puzzle_Def renames Definitions (Idx);
      Multiplier : constant Positive :=
        (if Def.Rule1 = Rule_Double or else Def.Rule2 = Rule_Double then 2 else 1)
        * (if Def.Rule1 = Rule_Triple or else Def.Rule2 = Rule_Triple then 3 else 1);
   begin
      --  Leave the bag at its default and preserve every caller RNG stream.
      State :=
        (Config =>
           (Mode => Reflux_Extended,
            Story_Stage => Def.Story_Stage,
            Round_Index => 0,
            Difficulty => Diff_Straight,
            Player_Base_Max => Def.Player_Max,
            Active_Candles => 0,
            Active_Lost_Tier => 3,
            Active_Cursed_Count => 0,
            Coins => Def.Coins,
            One_Drink_Buff => False,
            Fragment_Seen => True,
            Sin_Unlocked_Mask => 127,
            Sin_V_Boost_Mask => 0,
            Soul_Trick_Ranks => [others => 0],
            Intolerant_Soul => False,
            Max_Hand_Size => 6,
            Seals => 0,
            Relics => (Held => Held_Relics (Def.Relics)),
            Party_Count => 1,
            PvP_Femme_Controlled => False,
            Starting_Cards => 0,
            Next_Round_Blessed => False,
            Next_Round_Drunkard => False,
            Next_Round_Miser => False,
            Puzzle_Legacy_Tax => True,
            others => <>),
         Phase => Phase_Prep_Cards,
         Outcome => Outcome_Ongoing,
         Turn_Number => 1,
         Player_Intox => Def.Player_Intox,
         Player_Max => Def.Player_Max,
         Femme_Intox => Def.Femme_Intox,
         Femme_Max => Def.Femme_Max,
         Coins => Def.Coins,
         Tray_Count => Def.Tray_Count,
         Tray_Drinks => Tray_Drink_Array (Def.Tray_Drinks),
         Tray_Peeked_Mask => Def.Tray_Peeked_Mask,
         Lineup_Drinks => Tray_Drink_Array (Def.Tray_Drinks),
         Hand_Count => Def.Hand_Count,
         Active_Rules => [Def.Rule1, Def.Rule2],
         Player_Picks_Remaining => 1,
         Femme_Picks_Remaining => 1,
      others => <>);

      for I in 1 .. Def.Tray_Count loop
         declare
            Base : constant ABV_Value := Base_ABV (State.Tray_Drinks (I), Def.Femme_Intox);
         begin
            State.Tray_Base_ABVs (I) := Base;
            State.Tray_Effective_ABVs (I) :=
              (if Base > 0 then ABV_Value'Min (99, Base * Multiplier) else Base);
         end;
      end loop;

      for I in 1 .. Def.Hand_Count loop
         State.Hand (I) := (Def.Hand (I).Card, Def.Hand (I).Tier,
                            Def.Hand (I).TTL, Active => True);
      end loop;

      State.Iron_Stomach_Ready := Has_Relic (State.Config.Relics, Iron_Stomach);
      Evaluate_Tray_Adjacency (State.Tray_Drinks, State.Tray_Base_ABVs,
                               State.Tray_Count, True, State.Chemistry);
   end Load_Puzzle;
end OpenReflux.Puzzles;
