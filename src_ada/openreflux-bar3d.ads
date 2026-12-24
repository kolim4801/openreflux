with OpenReflux.RNG;
with Interfaces;
with System;

package OpenReflux.Bar3D is
   use Interfaces;

   -- Prompt IDs are Zone_Id'Pos + 1; zero means no nearby zone.
   type Zone_Id is (Zone_Stool, Zone_Wall_Mirror, Zone_Bar_Armor_Triptych3,
                    Zone_Barflies, Zone_Restroom_Door, Zone_Room_Door,
                    Zone_Restroom_Mirror, Zone_Restroom_Triptych2,
                    Zone_Crimson_Stairs, Zone_Bar_Return,
                    Zone_Room_Triptych1, Zone_Room_Bed_Exit, Zone_Bunny,
                    Zone_Stat_Soul, Zone_Buff_Soul, Zone_Relic_Shop);

   subtype Painting_Number is Positive range 1 .. 3;
   subtype Soul_Index is Natural range 0 .. 53;
   subtype Bunny_Spot_Index is Natural range 0 .. 7;

   type Bar3D_State is record
      Location : Location_Kind := Loc_Bar;
      Pos_X, Pos_Y, Pos_Z, Yaw_Rad, Pitch_Rad : Float := 0.0;
      Active_Prompt : Natural range 0 .. 32 := 0;
      Bunny_Spots_Mask : Unsigned_8 := 0;
      Active_Bunny : Bunny_Spot_Index := 0;
      Triptych_Progress : Natural range 0 .. 3 := 0;
      One_Night_Room_Visits : Natural range 0 .. 3 := 0;
      One_Drink_Chat_Buff : Boolean := False;
      Earned_Souls_Mask : Unsigned_64 := 0;
      Earned_Cursed_Count, Active_Cursed_Count : Natural range 0 .. 3 := 0;
      Earned_Lost_Tier, Active_Lost_Tier : Natural range 0 .. 3 := 0;
      Earned_Candles, Active_Candles : Candle_Count := 0;
      Earned_Virtue_Count, Active_Virtue_Count : Natural range 0 .. 7 := 0;
      Darling_Died_Unlocked : Boolean := False;
      Room_Door_Unlocked : Boolean := False;
      Pandoras_Box_Triggered : Boolean := False;
      Lussuria_Triggered : Boolean := False;
      Triggered_Ending : Natural range 0 .. 11 := 0;
      Stat_Soul_Available : Boolean := False;
      Buff_Soul_Available : Boolean := False;
      Relic_Shop_Available : Boolean := False;
   end record;

   type Obstacle is record
      Min_X, Max_X, Min_Z, Max_Z : Float := 0.0;
   end record;
   type Furniture_Bounds is array (0 .. 2) of Obstacle;

   type Nav_Point is record
      X, Z : Float := 0.0;
   end record;
   subtype Bar_Zone is Zone_Id range Zone_Stool .. Zone_Room_Door;
   type Nav_Markers is array (Bar_Zone) of Nav_Point;
   type Rabbit_Markers is array (Bunny_Spot_Index) of Nav_Point;
   type Bar_Navigation is record
      Cells : System.Address := System.Null_Address;
      Width, Height : Natural := 0;
      Origin : Nav_Point;
      Cell_Size : Float := 1.0;
      Walk_Speed : Float := 1.0;
      Eye_Height : Float := 1.45;
      Markers : Nav_Markers := [others => (others => <>)];
      Rabbits : Rabbit_Markers := [others => (others => <>)];
      Rabbit_Mask : Unsigned_8 := 0;
   end record;

   procedure Init (State : out Bar3D_State);
   function Cursed_Max_Bonus (Count : Natural) return Natural with Global => null;
   -- Movement follows camera yaw. DT is in seconds.
   procedure Step_Movement (State : in out Bar3D_State;
                            Move_X, Move_Y, Look_Yaw, Look_Pitch : Float; DT : Float;
                            Furniture : Furniture_Bounds := [others => (others => <>)];
                            Walking_Scale : Float := 1.0;
                            Navigation : Bar_Navigation := (others => <>);
                            Movement_DT : Float := -1.0;
                            Extra_Wall : Obstacle := (others => <>));
   procedure Inspect_Triptych (State : in out Bar3D_State;
                               Painting : Painting_Number;
                               Has_Lost_This_Run : Boolean;
                               Triggered_Pandora : out Boolean);
   procedure Climb_Restroom_Stairs (State : in out Bar3D_State;
                                    RNG : in out OpenReflux.RNG.RNG_State;
                                    Triggered_Darling_Died : out Boolean);
   procedure Enter_Femme_Room (State : in out Bar3D_State;
                               Triggered_Lussuria : out Boolean);
   procedure Set_Mirror_Loadout (State : in out Bar3D_State;
                                 Cursed, Lost, Candles, Virtue : Natural;
                                 OK : out Boolean);
   procedure Purchase_Soul (State : in out Bar3D_State;
                            Soul_Bit : Soul_Index; Price : Coin_Balance;
                            Coins : in out Coin_Balance; OK : out Boolean; Unique : Boolean := True);
   procedure Inspect_Bunny_Spot (State : in out Bar3D_State;
                                 Spot : Bunny_Spot_Index);
end OpenReflux.Bar3D;
