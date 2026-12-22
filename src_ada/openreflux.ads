package OpenReflux is
   pragma Pure;

   subtype ABV_Value is Integer range -3 .. 99;
   subtype Intox_Value is Integer range 0 .. 999;
   subtype Max_Cap_Value is Integer range 0 .. 500;
   subtype Coin_Balance is Integer range 0 .. 999;
   subtype Candle_Count is Integer range 0 .. 3;
   subtype Player_Lvl is Integer range 1 .. 20;
   subtype Tray_Slot is Integer range 1 .. 5;
   subtype Hand_Slot is Integer range 1 .. 10;
   subtype Stage_Lvl is Integer range 1 .. 5;
   subtype Seal_Tier is Integer range 0 .. 7;
   subtype Ending_Count_Index is Integer range 1 .. 11;

   type Ruleset_Mode is (Classic_101, Reflux_Extended);
   for Ruleset_Mode use (Classic_101 => 0, Reflux_Extended => 1);
   type Scene_Mode is (Scene_Title, Scene_Tabletop, Scene_Bar3D,
                       Scene_Restroom3D, Scene_Room3D, Scene_Flowchart, Scene_Prologue, Scene_Prologue_Walk, Scene_Painting);
   for Scene_Mode use (Scene_Title => 0, Scene_Tabletop => 1, Scene_Bar3D => 2,
                       Scene_Restroom3D => 3, Scene_Room3D => 4, Scene_Flowchart => 5, Scene_Prologue => 6,
                       Scene_Prologue_Walk => 7, Scene_Painting => 8);
   type Drink_Id is (Drink_None, Drink_Hellmouth, Drink_Hellquila, Drink_Water,
                     Drink_Hellspirytus, Drink_Lucifabsinthe, Drink_Belphemead,
                     Drink_Asmoretto, Drink_Satavodka, Drink_Mammotreau,
                     Drink_Leviavit, Drink_Beelzebourbon, Drink_Astaquila);
   for Drink_Id use (Drink_None => 0, Drink_Hellmouth => 1, Drink_Hellquila => 2,
                     Drink_Water => 3, Drink_Hellspirytus => 4, Drink_Lucifabsinthe => 5,
                     Drink_Belphemead => 6, Drink_Asmoretto => 7, Drink_Satavodka => 8,
                     Drink_Mammotreau => 9, Drink_Leviavit => 10,
                     Drink_Beelzebourbon => 11, Drink_Astaquila => 12);
   type Card_Id is (Card_None, Card_Check, Card_Cool_Off, Card_Demons_Blessing,
                    Card_Heaven_Or_Hell, Card_Doping, Card_Resetting_Shot,
                    Card_Demons_Liver, Card_Bad_Buzz, Card_Double_Fist,
                    Card_Bell_Of_Confusion, Card_Breakthrough, Card_Pukey_Kiss);
   for Card_Id use (Card_None => 0, Card_Check => 1, Card_Cool_Off => 2,
                    Card_Demons_Blessing => 3, Card_Heaven_Or_Hell => 4,
                    Card_Doping => 5, Card_Resetting_Shot => 6, Card_Demons_Liver => 7,
                    Card_Bad_Buzz => 8, Card_Double_Fist => 9,
                    Card_Bell_Of_Confusion => 10, Card_Breakthrough => 11,
                    Card_Pukey_Kiss => 12);
   type Trick_Catalog_Index is range 0 .. 9;
   Trick_Catalog_Order : constant array (Trick_Catalog_Index) of Card_Id :=
     [Card_Check, Card_Double_Fist, Card_Cool_Off, Card_Demons_Blessing, Card_Bell_Of_Confusion,
      Card_Breakthrough, Card_Doping, Card_Heaven_Or_Hell, Card_Pukey_Kiss, Card_Resetting_Shot];
   type Rule_Id is (Rule_None, Rule_Double, Rule_Triple, Rule_Water_Chaser,
                    Rule_Hellspirytus, Rule_Astaquila, Rule_Chaos_Trick,
                    Rule_Sudden_Death, Rule_Brain_Fog, Rule_Armageddon, Rule_Limit,
                    Rule_Demons_Decree, Rule_Hangover, Rule_Trick_Tax,
                    Rule_Femmes_Blessing, Rule_Last_Call);
   for Rule_Id use (Rule_None => 0, Rule_Double => 1, Rule_Triple => 2,
                    Rule_Water_Chaser => 3, Rule_Hellspirytus => 4,
                    Rule_Astaquila => 5, Rule_Chaos_Trick => 6, Rule_Sudden_Death => 7,
                    Rule_Brain_Fog => 8, Rule_Armageddon => 9, Rule_Limit => 10,
                    Rule_Demons_Decree => 11, Rule_Hangover => 12, Rule_Trick_Tax => 13,
                    Rule_Femmes_Blessing => 14, Rule_Last_Call => 15);
   type Ending_Id is (Ending_Perdition, Ending_Self_Pollution, Ending_Darling_Died,
                      Ending_Pandoras_Box, Ending_Lussuria, Ending_Cocytus,
                      Ending_Behold_Hell_Within, Ending_Riveder_Le_Stelle,
                      Ending_Goddess_Regained, Ending_Paradise_Lost, Ending_Toast_To_Hell);
   type Match_Phase is (Phase_Lineup_And_Change, Phase_Shuffle_And_Chemistry,
                        Phase_Prep_Cards, Phase_Glass_Pick, Phase_Resolution_And_Rules,
                        Phase_Match_Over);
   for Match_Phase use (Phase_Lineup_And_Change => 0, Phase_Shuffle_And_Chemistry => 1,
                        Phase_Prep_Cards => 2, Phase_Glass_Pick => 3,
                        Phase_Resolution_And_Rules => 4, Phase_Match_Over => 5);
   type Location_Kind is (Loc_Bar, Loc_Restroom, Loc_Restroom_Overkill_Pending, Loc_Room);
   for Location_Kind use (Loc_Bar => 0, Loc_Restroom => 1,
                          Loc_Restroom_Overkill_Pending => 2, Loc_Room => 3);
   type Bluff_Emote is (Bluff_None, Bluff_Smirk, Bluff_Bored_Low_ABV,
                        Bluff_Excited_High_ABV, Bluff_Flustered);
   for Bluff_Emote use (Bluff_None => 0, Bluff_Smirk => 1, Bluff_Bored_Low_ABV => 2,
                        Bluff_Excited_High_ABV => 3, Bluff_Flustered => 4);
   type Difficulty_Mode is (Diff_Straight, Diff_Strong);
   for Difficulty_Mode use (Diff_Straight => 0, Diff_Strong => 1);
   subtype Card_Tier is Natural range 0 .. 4;
   type Card_Level_Array is array (Card_Id range Card_Check .. Card_Pukey_Kiss) of Card_Tier;
end OpenReflux;
