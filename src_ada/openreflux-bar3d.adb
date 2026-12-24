with Ada.Numerics.Elementary_Functions;
with System.Storage_Elements;

package body OpenReflux.Bar3D is

   procedure Init (State : out Bar3D_State) is
   begin
      State := (others => <>);
   end Init;

   function Cursed_Max_Bonus (Count : Natural) return Natural is
     (case Count is
         when 0 => 0,
         when 1 => 5,
         when 2 => 13,
         when others => 25);

   procedure Step_Movement (State : in out Bar3D_State;
                            Move_X, Move_Y, Look_Yaw, Look_Pitch : Float; DT : Float;
                            Furniture : Furniture_Bounds := [others => (others => <>)];
                            Walking_Scale : Float := 1.0;
                            Navigation : Bar_Navigation := (others => <>);
                            Movement_DT : Float := -1.0;
                            Extra_Wall : Obstacle := (others => <>)) is
      use System.Storage_Elements;
      use type System.Address;
      use Ada.Numerics.Elementary_Functions;
      Pi : constant Float := Ada.Numerics.Pi;
      Pitch_Limit : constant Float := Pi * 4.0 / 9.0;
      Radius : constant Float := 0.18;
      Extra_Zone_Radius_Squared : constant Float := 0.75 * 0.75;
      Time : constant Float := Float'Max (0.0, Float'Min (DT, 1.0));
      Move_Time : constant Float := (if Movement_DT < 0.0 then Time else Float'Min (Movement_DT, 0.1));
      Steps : constant Positive := Positive'Max (1, Natural (Float'Ceiling (Move_Time * 60.0)));
      X_Limit, Z_Limit, Candidate, C, S : Float;
      Lateral : constant Float := Float'Max (-1.0, Float'Min (Move_X, 1.0));
      Longitudinal : constant Float := Float'Max (-1.0, Float'Min (Move_Y, 1.0));
      Distance_Scale : constant Float :=
        (Move_Time / Float (Steps)) * Walking_Scale / Float'Max (1.0, Sqrt (Lateral * Lateral + Longitudinal * Longitudinal));
      Best : Float := 1.0;
      Imported : constant Boolean := State.Location = Loc_Bar and then
        Navigation.Cells /= System.Null_Address;
      function Clear (X, Z : Float) return Boolean is
      begin
         if State.Location /= Loc_Bar then
            return True;
         elsif Extra_Wall.Min_X < Extra_Wall.Max_X and then Extra_Wall.Min_Z < Extra_Wall.Max_Z
           and then X in Extra_Wall.Min_X - Radius .. Extra_Wall.Max_X + Radius
           and then Z in Extra_Wall.Min_Z - Radius .. Extra_Wall.Max_Z + Radius
         then
            return False;
         elsif Imported then
            declare
               Col : constant Integer := Integer (Float'Floor ((X - Navigation.Origin.X) / Navigation.Cell_Size));
               Row : constant Integer := Integer (Float'Floor ((Z - Navigation.Origin.Z) / Navigation.Cell_Size));
            begin
               if Col not in 0 .. Navigation.Width - 1 or else Row not in 0 .. Navigation.Height - 1 then
                  return False;
               end if;
               declare
                  Cell : Unsigned_8 with Import, Address =>
                    Navigation.Cells + Storage_Offset (Row * Navigation.Width + Col);
               begin
                  return Cell = 1;
               end;
            end;
         else
            return (for all Prop of Furniture =>
                      Prop.Min_X >= Prop.Max_X or else Prop.Min_Z >= Prop.Max_Z or else
                        X < Prop.Min_X - Radius or else X > Prop.Max_X + Radius or else
                        Z < Prop.Min_Z - Radius or else Z > Prop.Max_Z + Radius);
         end if;
      end Clear;
      procedure Consider (Zone : Zone_Id; X, Z : Float; Spot : Bunny_Spot_Index := 0) is
         DX : constant Float := State.Pos_X - X;
         DZ : constant Float := State.Pos_Z - Z;
         Distance : constant Float := DX * DX + DZ * DZ;
      begin
         if (if Zone in Zone_Stat_Soul .. Zone_Relic_Shop
             then Distance < Best and then Distance <= Extra_Zone_Radius_Squared
             else Distance <= Best)
         then
            Best := Distance;
            State.Active_Prompt := Zone_Id'Pos (Zone) + 1;
            State.Active_Bunny := Spot;
         end if;
      end Consider;
   begin
      case State.Location is
         when Loc_Bar =>
            X_Limit := (if Imported then 9.0 else 4.0 - Radius);
            Z_Limit := (if Imported then 8.0 else 4.0 - Radius);
         when Loc_Restroom | Loc_Restroom_Overkill_Pending =>
            X_Limit := 3.0; Z_Limit := 3.0;
         when Loc_Room => X_Limit := 3.0; Z_Limit := 3.0;
      end case;
      State.Yaw_Rad := Float'Remainder
        (State.Yaw_Rad - Float'Max (-Pi, Float'Min (Look_Yaw, Pi)) * Time, 2.0 * Pi);
      State.Pitch_Rad := Float'Max (-Pitch_Limit, Float'Min (Pitch_Limit,
        State.Pitch_Rad - Float'Max (-Pi, Float'Min (Look_Pitch, Pi)) * Time));
      C := Cos (State.Yaw_Rad);
      S := Sin (State.Yaw_Rad);
      -- Test each axis independently so a diagonal step can slide along an edge.
      for Step in 1 .. Steps loop
         Candidate := Float'Max (-X_Limit, Float'Min (X_Limit,
           State.Pos_X + (C * Lateral + S * Longitudinal) * Distance_Scale));
         if Clear (Candidate, State.Pos_Z) then State.Pos_X := Candidate; end if;
         Candidate := Float'Max (-Z_Limit, Float'Min (Z_Limit,
           State.Pos_Z + (-S * Lateral + C * Longitudinal) * Distance_Scale));
         if Clear (State.Pos_X, Candidate) then State.Pos_Z := Candidate; end if;
      end loop;
      State.Pos_Y := 0.0;
      State.Active_Prompt := 0;
      case State.Location is
         when Loc_Bar =>
            if Imported then
               for Zone in Bar_Zone loop
                  if Zone = Zone_Wall_Mirror then
                     declare
                        Mirror : Nav_Point renames Navigation.Markers (Zone);
                        DX : constant Float := Mirror.X - State.Pos_X;
                        DZ : constant Float := Mirror.Z - State.Pos_Z;
                        Distance : constant Float := DX * DX + DZ * DZ;
                     begin
                        if Distance <= 0.16 or else (Distance <= 0.90 and then -S * DX - C * DZ > 0.35) then
                           Consider (Zone, Mirror.X, Mirror.Z);
                        end if;
                     end;
                  elsif Zone /= Zone_Room_Door or else State.Room_Door_Unlocked then
                     Consider (Zone, Navigation.Markers (Zone).X, Navigation.Markers (Zone).Z);
                  end if;
               end loop;
               for Spot in Bunny_Spot_Index loop
                  declare
                     Flag : constant Unsigned_8 := Interfaces.Shift_Left (Unsigned_8'(1), Spot);
                     Rabbit : Nav_Point renames Navigation.Rabbits (Spot);
                     DX : constant Float := Rabbit.X - State.Pos_X;
                     DZ : constant Float := Rabbit.Z - State.Pos_Z;
                  begin
                     if (Navigation.Rabbit_Mask and Flag) /= 0
                       and then (State.Bunny_Spots_Mask and Flag) = 0
                       and then (DX * DX + DZ * DZ <= 0.16 or else -S * DX - C * DZ > 0.0)
                     then
                        Consider (Zone_Bunny, Rabbit.X, Rabbit.Z, Spot);
                     end if;
                  end;
               end loop;
            else
               Consider (Zone_Stool, 0.0, 0.0);
               Consider (Zone_Wall_Mirror, -4.5, 0.0);
               Consider (Zone_Bar_Armor_Triptych3, -4.0, 3.5);
               Consider (Zone_Barflies, 2.0, 0.0);
               Consider (Zone_Restroom_Door, 4.5, -2.0);
               if State.Room_Door_Unlocked then
                  Consider (Zone_Room_Door, 4.5, 2.0);
               end if;
            end if;
            if State.Stat_Soul_Available then
               Consider (Zone_Stat_Soul, 1.35, 0.85);
            end if;
            if State.Buff_Soul_Available then
               Consider (Zone_Buff_Soul, -1.55, -0.25);
            end if;
            if State.Relic_Shop_Available then
               Consider (Zone_Relic_Shop, 3.95, 0.65);
            end if;
         when Loc_Restroom | Loc_Restroom_Overkill_Pending =>
            Consider (Zone_Restroom_Mirror, -2.5, 0.0);
            Consider (Zone_Restroom_Triptych2, 0.0, 2.5);
            Consider (Zone_Crimson_Stairs, 2.5, 1.0);
            Consider (Zone_Bar_Return, 0.0, -2.5);
         when Loc_Room =>
            Consider (Zone_Room_Triptych1, -2.5, 0.0);
            Consider (Zone_Room_Bed_Exit, 2.5, 0.0);
      end case;
   end Step_Movement;

   procedure Inspect_Triptych (State : in out Bar3D_State;
                               Painting : Painting_Number;
                               Has_Lost_This_Run : Boolean;
                               Triggered_Pandora : out Boolean) is
      Available : constant Boolean :=
        (Painting = 1 and then State.Location = Loc_Room
         and then State.One_Night_Room_Visits >= 1)
        or else (Painting = 2 and then Has_Lost_This_Run
                 and then (State.Location = Loc_Restroom
                           or else State.Location = Loc_Restroom_Overkill_Pending))
        or else (Painting = 3 and then State.Location = Loc_Bar);
   begin
      Triggered_Pandora := False;
      if not Available or else State.Triptych_Progress = 3 then
         return;
      end if;
      if Painting = State.Triptych_Progress + 1 then
         State.Triptych_Progress := Painting;
         if Painting = 3 then
            State.Pandoras_Box_Triggered := True;
            State.Triggered_Ending := Ending_Id'Pos (Ending_Pandoras_Box) + 1;
            Triggered_Pandora := True;
         end if;
      else
         State.Triptych_Progress := 0;
      end if;
   end Inspect_Triptych;

   procedure Climb_Restroom_Stairs (State : in out Bar3D_State;
                                    RNG : in out OpenReflux.RNG.RNG_State;
                                    Triggered_Darling_Died : out Boolean) is
      Chance : Natural;
   begin
      Triggered_Darling_Died := False;
      if State.Location /= Loc_Restroom_Overkill_Pending then
         return;
      end if;
      if State.Darling_Died_Unlocked then Chance := 5; else Chance := 50; end if;
      if OpenReflux.RNG.Next_Percent (RNG, OpenReflux.RNG.Stream_Femme_AI) < Chance then
         State.Darling_Died_Unlocked := True;
         State.Triggered_Ending := Ending_Id'Pos (Ending_Darling_Died) + 1;
         Triggered_Darling_Died := True;
      end if;
      -- Consume the pending loss so repeated interaction cannot reroll it.
      State.Location := Loc_Restroom;
   end Climb_Restroom_Stairs;

   procedure Enter_Femme_Room (State : in out Bar3D_State;
                               Triggered_Lussuria : out Boolean) is
   begin
      Triggered_Lussuria := False;
      if State.Location = Loc_Room or else not State.Room_Door_Unlocked then
         return;
      end if;
      State.Location := Loc_Room;
      State.Active_Prompt := 0;
      if State.One_Night_Room_Visits < 3 then
         State.One_Night_Room_Visits := State.One_Night_Room_Visits + 1;
         if State.One_Night_Room_Visits = 3 then
            State.Lussuria_Triggered := True;
            State.Triggered_Ending := Ending_Id'Pos (Ending_Lussuria) + 1;
            Triggered_Lussuria := True;
         end if;
      end if;
   end Enter_Femme_Room;

   procedure Set_Mirror_Loadout (State : in out Bar3D_State;
                                 Cursed, Lost, Candles, Virtue : Natural;
                                 OK : out Boolean) is
   begin
      OK := Cursed <= State.Earned_Cursed_Count and then Lost <= State.Earned_Lost_Tier
        and then Candles <= Natural (State.Earned_Candles)
        and then Virtue <= State.Earned_Virtue_Count;
      if OK then
         State.Active_Cursed_Count := Cursed;
         State.Active_Lost_Tier := Lost;
         State.Active_Candles := Candle_Count (Candles);
         State.Active_Virtue_Count := Virtue;
      end if;
   end Set_Mirror_Loadout;

   procedure Purchase_Soul (State : in out Bar3D_State;
                            Soul_Bit : Soul_Index; Price : Coin_Balance;
                            Coins : in out Coin_Balance; OK : out Boolean; Unique : Boolean := True) is
      Bit : constant Unsigned_64 := Interfaces.Shift_Left (Unsigned_64'(1), Soul_Bit);
   begin
      OK := Coins >= Price and then (not Unique or else (State.Earned_Souls_Mask and Bit) = 0);
      if OK then
         Coins := Coins - Price;
         if Unique then State.Earned_Souls_Mask := State.Earned_Souls_Mask or Bit; end if;
      end if;
   end Purchase_Soul;

   procedure Inspect_Bunny_Spot (State : in out Bar3D_State;
                                 Spot : Bunny_Spot_Index) is
      Flag : constant Unsigned_8 := Interfaces.Shift_Left (Unsigned_8'(1), Spot);
   begin
      State.Bunny_Spots_Mask := State.Bunny_Spots_Mask or Flag;
   end Inspect_Bunny_Spot;
end OpenReflux.Bar3D;
