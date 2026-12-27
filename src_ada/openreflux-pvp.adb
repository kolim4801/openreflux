with System.Storage_Elements;
with System.Address_To_Access_Conversions;
with OpenReflux.Seals;

package body OpenReflux.PvP is
   use type System.Address;
   use System.Storage_Elements;
   package Chars is new System.Address_To_Access_Conversions (Character);

   --  SHA-256 blocks are sixteen big-endian words, independent of host order.
   subtype Word is Unsigned_32;
   type Block is array (0 .. 15) of Word;
   type Digest is array (0 .. 7) of Word;
   Initial : constant Digest :=
     [16#6A09E667#, 16#BB67AE85#, 16#3C6EF372#, 16#A54FF53A#,
      16#510E527F#, 16#9B05688C#, 16#1F83D9AB#, 16#5BE0CD19#];
   type Schedule is array (0 .. 63) of Word;
   K : constant Schedule :=
     [16#428A2F98#, 16#71374491#, 16#B5C0FBCF#, 16#E9B5DBA5#,
      16#3956C25B#, 16#59F111F1#, 16#923F82A4#, 16#AB1C5ED5#,
      16#D807AA98#, 16#12835B01#, 16#243185BE#, 16#550C7DC3#,
      16#72BE5D74#, 16#80DEB1FE#, 16#9BDC06A7#, 16#C19BF174#,
      16#E49B69C1#, 16#EFBE4786#, 16#0FC19DC6#, 16#240CA1CC#,
      16#2DE92C6F#, 16#4A7484AA#, 16#5CB0A9DC#, 16#76F988DA#,
      16#983E5152#, 16#A831C66D#, 16#B00327C8#, 16#BF597FC7#,
      16#C6E00BF3#, 16#D5A79147#, 16#06CA6351#, 16#14292967#,
      16#27B70A85#, 16#2E1B2138#, 16#4D2C6DFC#, 16#53380D13#,
      16#650A7354#, 16#766A0ABB#, 16#81C2C92E#, 16#92722C85#,
      16#A2BFE8A1#, 16#A81A664B#, 16#C24B8B70#, 16#C76C51A3#,
      16#D192E819#, 16#D6990624#, 16#F40E3585#, 16#106AA070#,
      16#19A4C116#, 16#1E376C08#, 16#2748774C#, 16#34B0BCB5#,
      16#391C0CB3#, 16#4ED8AA4A#, 16#5B9CCA4F#, 16#682E6FF3#,
      16#748F82EE#, 16#78A5636F#, 16#84C87814#, 16#8CC70208#,
      16#90BEFFFA#, 16#A4506CEB#, 16#BEF9A3F7#, 16#C67178F2#];

   procedure Compress (Hash : in out Digest; Data : Block) is
      W : Schedule;
      A : Word := Hash (0);
      B : Word := Hash (1);
      C : Word := Hash (2);
      D : Word := Hash (3);
      E : Word := Hash (4);
      F : Word := Hash (5);
      G : Word := Hash (6);
      H : Word := Hash (7);
      X, Y, T1, T2 : Word;
   begin
      for I in Data'Range loop
         W (I) := Data (I);
      end loop;
      for I in 16 .. W'Last loop
         X := W (I - 15);
         Y := W (I - 2);
         W (I) := W (I - 16) + W (I - 7)
           + (Rotate_Right (X, 7) xor Rotate_Right (X, 18) xor Shift_Right (X, 3))
           + (Rotate_Right (Y, 17) xor Rotate_Right (Y, 19) xor Shift_Right (Y, 10));
      end loop;
      for I in W'Range loop
         T1 := H + (Rotate_Right (E, 6) xor Rotate_Right (E, 11) xor Rotate_Right (E, 25))
           + ((E and F) xor ((not E) and G)) + K (I) + W (I);
         T2 := (Rotate_Right (A, 2) xor Rotate_Right (A, 13) xor Rotate_Right (A, 22))
           + ((A and B) xor (A and C) xor (B and C));
         H := G; G := F; F := E; E := D + T1;
         D := C; C := B; B := A; A := T1 + T2;
      end loop;
      Hash := [Hash (0) + A, Hash (1) + B, Hash (2) + C, Hash (3) + D,
               Hash (4) + E, Hash (5) + F, Hash (6) + G, Hash (7) + H];
   end Compress;

   function Swap_Bytes (V : Word) return Word is
     (Shift_Left (V, 24) or (Rotate_Right (V, 24) and 16#00FF0000#)
      or (Rotate_Right (V, 8) and 16#0000FF00#) or Shift_Right (V, 24));

   function Compute_Expected_Token
     (PIN : PIN_Type; Seat : Seat_Id_Type; Salt : Unsigned_32 := 0) return Unsigned_32
   is
      --  Key = LE16(PIN) || LE32(Salt), zero-padded to 64 bytes.
      P : constant Word := Swap_Bytes (Word (PIN));
      S : constant Word := Swap_Bytes (Salt);
      Key : constant Block :=
        [0 => P or Shift_Right (S, 16), 1 => Shift_Left (S, 16), others => 0];
      Pad : Block;
      Inner, Outer : Digest := Initial;
      --  Message = LE16(PIN) || Seat || LE32(Salt), followed by SHA padding.
      Tail : Block :=
        [0 => P or Shift_Left (Word (Seat), 8) or Shift_Right (S, 24),
         1 => Shift_Left (S, 8) or 16#80#, 15 => (64 + 7) * 8, others => 0];
   begin
      for I in Pad'Range loop
         Pad (I) := Key (I) xor 16#36363636#;
      end loop;
      Compress (Inner, Pad);
      Compress (Inner, Tail);
      for I in Pad'Range loop
         Pad (I) := Key (I) xor 16#5C5C5C5C#;
      end loop;
      Compress (Outer, Pad);
      Tail := [8 => 16#80000000#, 15 => (64 + 32) * 8, others => 0];
      for I in Inner'Range loop
         Tail (I) := Inner (I);
      end loop;
      Compress (Outer, Tail);
      return Swap_Bytes (Outer (0));
   end Compute_Expected_Token;

   function Get_Seat_Token (State : PvP_State; Seat : Seat_Id_Type) return Unsigned_32 is
     (Compute_Expected_Token (State.PIN, Seat, State.Salt));

   function Majority_Vote (State : PvP_State) return Natural is
      Winner : Natural := 0;
      Highest : Unsigned_8 := 0;
   begin
      for I in State.Crowd_Votes'Range loop
         if State.Crowd_Votes (I) > Highest then
            Highest := State.Crowd_Votes (I);
            Winner := I;
         end if;
      end loop;
      return Winner;
   end Majority_Vote;

   procedure Start_Party_Match
     (State : out PvP_State; Match : out OpenReflux.Match.Match_State;
      Config : OpenReflux.Match.Match_Config; RNG : in out OpenReflux.RNG.RNG_State;
      PIN : PIN_Type; Salt : Unsigned_32; Party_Count : Seat_Id_Type)
   is
      Cfg : OpenReflux.Match.Match_Config := Config;
      OK : Boolean;
      Free_Changes : Natural range 0 .. 5;
   begin
      Cfg.Party_Count := Positive (Party_Count);
      Cfg.PvP_Femme_Controlled := False;
      State := (PIN => PIN, Salt => Salt, Mode => Party_Roulette,
                Party_Count => Party_Count, others => <>);
      OpenReflux.Match.Begin_Match (Match, Cfg, RNG);
      Match.Tray_Count := Tray_Slot (Integer'Max (4, Integer (Party_Count) + 1));
      Free_Changes := Match.Free_Changes_Left;
      OpenReflux.Match.Change_Lineup (Match, RNG, OK);
      Match.Free_Changes_Left := Free_Changes;
   end Start_Party_Match;

   procedure Sync_Turn (State : in out PvP_State; Match : OpenReflux.Match.Match_State) is
   begin
      if State.Observed_Turn /= Match.Turn_Number then
         State.Observed_Turn := Match.Turn_Number;
         State.Bluff_Tokens := 1;
         State.Active_Bluff_Emote := Bluff_None;
         State.Clock_Active := False;
         State.Crowd_Votes := [others => 0];
         State.Crowd_Voted_Mask := 0;
         State.Crowd_Vote_Active := Match.Rule_Draft_Pending;
         if State.Mode = Party_Roulette then
            State.Current_Seat := Seat_Id_Type
              ((Match.Turn_Number - 1) mod Natural (State.Party_Count) + 1);
         end if;
      elsif State.Crowd_Vote_Active and then not Match.Rule_Draft_Pending then
         State.Crowd_Votes := [others => 0];
         State.Crowd_Voted_Mask := 0;
         State.Crowd_Vote_Active := False;
      end if;
   end Sync_Turn;

   procedure Apply_Cmd
     (State : in out PvP_State; Match : in out OpenReflux.Match.Match_State;
      RNG : in out OpenReflux.RNG.RNG_State; Seat_Id : Unsigned_8;
      Cmd : PvP_Command; Accepted : out Boolean)
   is
      Mask : Unsigned_8;
      Pin_Value : Natural;
   begin
      Accepted := False;
      Sync_Turn (State, Match);
      if Seat_Id not in Seat_Id_Type or else
        (State.Mode = Party_Roulette and then Seat_Id > State.Party_Count)
      then
         return;
      end if;
      Mask := Shift_Left (Unsigned_8 (1), Natural (Seat_Id - 1));
      if Cmd.Msg_Type = 1 then
         Pin_Value := Natural (Cmd.Arg_Primary) * 100 + Natural (Cmd.Arg_Secondary);
         if ((Cmd.Arg_Primary /= 0 or else Cmd.Arg_Secondary /= 0)
             and then Cmd.Arg_Primary <= 99 and then Cmd.Arg_Secondary <= 99
             and then Pin_Value = State.PIN)
           or else Cmd.Session_Token = Unsigned_32 (State.PIN)
           or else Cmd.Session_Token = Get_Seat_Token (State, Seat_Id)
         then
            State.Connected_Mask := State.Connected_Mask or Mask;
            Accepted := True;
         end if;
         return;
      elsif Cmd.Msg_Type = 5 then
         --  Host-only socket closure, independent of turn and session token.
         if (State.Connected_Mask and Mask) /= 0 then
            State.Connected_Mask := State.Connected_Mask and (not Mask);
            if State.Connected_Mask = 0 then
               State.Active_Bluff_Emote := Bluff_None;
            end if;
            Accepted := True;
         end if;
         return;
      elsif Cmd.Msg_Type = 6 then
         if Match.Rule_Draft_Pending and then
           (State.Connected_Mask and Mask) /= 0 and then
           Cmd.Session_Token = Get_Seat_Token (State, Seat_Id) and then
           Cmd.Arg_Primary in 1 .. 3 and then
           (State.Crowd_Voted_Mask and Mask) = 0
         then
            if State.Crowd_Votes (Natural (Cmd.Arg_Primary)) < Unsigned_8'Last then
               State.Crowd_Votes (Natural (Cmd.Arg_Primary)) :=
                 State.Crowd_Votes (Natural (Cmd.Arg_Primary)) + 1;
            end if;
            State.Crowd_Voted_Mask := State.Crowd_Voted_Mask or Mask;
            State.Crowd_Vote_Active := True;
            Accepted := True;
         end if;
         return;
      end if;
      if (State.Connected_Mask and Mask) = 0 or else
        Cmd.Session_Token /= Get_Seat_Token (State, Seat_Id) or else
        Seat_Id /= State.Current_Seat
      then
         return;
      end if;
      case Cmd.Msg_Type is
         when 2 =>
            if Cmd.Arg_Primary in 1 .. 3 then
               OpenReflux.Match.Apply_PvP_Rule_Choice
                 (Match, Natural (Cmd.Arg_Primary), RNG, Accepted);
            end if;
         when 3 =>
            if Cmd.Arg_Primary in 1 .. Unsigned_8 (Match.Tray_Count) then
               if State.Mode = Party_Roulette then
                  if Match.Phase = Phase_Glass_Pick and then
                    Match.Player_Picks_Remaining > 0 and then
                    Match.Tray_Drinks (Integer (Cmd.Arg_Primary)) /= Drink_None and then
                    (Match.Tray_Consumed_Mask and Shift_Left
                       (Unsigned_8 (1), Natural (Cmd.Arg_Primary - 1))) = 0
                  then
                     OpenReflux.Match.Pick_Player_Glass
                       (Match, RNG, Integer (Cmd.Arg_Primary));
                     Accepted := True;
                  end if;
               else
                  OpenReflux.Match.Apply_PvP_Glass_Choice
                    (Match, Integer (Cmd.Arg_Primary), Accepted);
                  if Accepted then
                     OpenReflux.Match.Step_Femme_Turn (Match, RNG);
                  end if;
               end if;
            end if;
         when 4 =>
            if State.Bluff_Tokens = 1 and then Cmd.Arg_Primary in 1 .. 4 then
               State.Bluff_Tokens := 0;
               State.Active_Bluff_Emote := Bluff_Emote'Val (Cmd.Arg_Primary);
               Accepted := True;
            end if;
         when others => null;
      end case;
      Sync_Turn (State, Match);
   end Apply_Cmd;

   procedure Tick_PvP_Clock
     (PvP : in out PvP_State; Match : in out OpenReflux.Match.Match_State;
      RNG : in out OpenReflux.RNG.RNG_State; DT_Ms : Natural)
   is
      Active : Boolean;
      OK : Boolean;
      Controlled : Boolean;
      Vote : Natural;
   begin
      Sync_Turn (PvP, Match);
      Active := Match.Rule_Draft_Pending or else
        (Match.Config.PvP_Femme_Controlled and then
         Match.Phase = Phase_Resolution_And_Rules);
      if not Active then
         PvP.Clock_Active := False;
         PvP.Clock_Ms := 15_000;
         return;
      end if;
      if not PvP.Clock_Active or else PvP.Clock_Draft /= Match.Rule_Draft_Pending then
         PvP.Clock_Ms := 15_000;
         PvP.Clock_Active := True;
         PvP.Clock_Draft := Match.Rule_Draft_Pending;
      end if;
      if DT_Ms >= PvP.Clock_Ms then
         PvP.Clock_Ms := 0;
      else
         PvP.Clock_Ms := PvP.Clock_Ms - DT_Ms;
      end if;
      if PvP.Clock_Ms = 0 or else
        (PvP.Connected_Mask and Shift_Left
          (Unsigned_8 (1), Natural (PvP.Current_Seat - 1))) = 0
      then
         if Match.Rule_Draft_Pending then
            Vote := Majority_Vote (PvP);
            if Vote = 0 then Vote := 1; end if;
            Controlled := Match.Config.PvP_Femme_Controlled;
            Match.Config.PvP_Femme_Controlled := True;
            OpenReflux.Match.Apply_PvP_Rule_Choice (Match, Vote, RNG, OK);
            Match.Config.PvP_Femme_Controlled := Controlled;
            PvP.Crowd_Votes := [others => 0];
            PvP.Crowd_Voted_Mask := 0;
            PvP.Crowd_Vote_Active := False;
         else
            Controlled := Match.Config.PvP_Femme_Controlled;
            Match.Config.PvP_Femme_Controlled := False;
            Match.Pending_Femme_Slot := 0;
            OpenReflux.Match.Step_Femme_Turn (Match, RNG);
            Match.Config.PvP_Femme_Controlled := Controlled;
         end if;
         PvP.Clock_Active := False;
         PvP.Clock_Ms := 15_000;
         Sync_Turn (PvP, Match);
      end if;
   end Tick_PvP_Clock;

   procedure Build_PvP_JSON
     (State : PvP_State; Match : OpenReflux.Match.Match_State;
      Seat_Id : Unsigned_8; Buf_Addr : System.Address; Buf_Cap : Natural;
      Out_Len : out Natural; Status_OK : out Boolean)
   is
      Pos : Natural := 0;
      Good : Boolean := True;
      Lineup : OpenReflux.Seals.Tray_Drink_Array := Match.Lineup_Drinks;
      Temp : Drink_Id;
      Best : Integer := Integer'First;
      Hint : Natural := 0;
      Eligible_Count : Natural := 0;
      Pick : Natural := 0;
      procedure Write_Str (S : String) is
      begin
         for C of S loop
            if Pos < Buf_Cap and then Buf_Addr /= System.Null_Address then
               Chars.To_Pointer (Buf_Addr + Storage_Offset (Pos)).all := C;
               Pos := Pos + 1;
            else
               Good := False;
            end if;
         end loop;
      end Write_Str;
      procedure Write_Int (V : Integer) is
         N : Natural;
         Num_Buffer : String (1 .. 10);
         First : Natural := Num_Buffer'Last;
      begin
         if V < 0 then
            Write_Str ("-");
            N := Natural (-V);
         else
            N := Natural (V);
         end if;
         loop
            Num_Buffer (First) := Character'Val (Character'Pos ('0') + N mod 10);
            N := N / 10;
            exit when N = 0;
            First := First - 1;
         end loop;
         Write_Str (Num_Buffer (First .. Num_Buffer'Last));
      end Write_Int;
      procedure Drink_Name (D : Drink_Id) is
      begin
         case D is
            when Drink_None => Write_Str ("None");
            when Drink_Hellmouth => Write_Str ("Hellmouth");
            when Drink_Hellquila => Write_Str ("Hellquila");
            when Drink_Water => Write_Str ("Water");
            when Drink_Hellspirytus => Write_Str ("Hellspirytus");
            when Drink_Lucifabsinthe => Write_Str ("Lucifabsinthe");
            when Drink_Belphemead => Write_Str ("Belphemead");
            when Drink_Asmoretto => Write_Str ("Asmoretto");
            when Drink_Satavodka => Write_Str ("Satavodka");
            when Drink_Mammotreau => Write_Str ("Mammotreau");
            when Drink_Leviavit => Write_Str ("Leviavit");
            when Drink_Beelzebourbon => Write_Str ("Beelzebourbon");
            when Drink_Astaquila => Write_Str ("Astaquila");
         end case;
      end Drink_Name;
      procedure Rule_Name (R : Rule_Id) is
      begin
         case R is
            when Rule_None => Write_Str ("None");
            when Rule_Double => Write_Str ("Double");
            when Rule_Triple => Write_Str ("Triple");
            when Rule_Water_Chaser => Write_Str ("Water Chaser");
            when Rule_Hellspirytus => Write_Str ("Hellspirytus");
            when Rule_Astaquila => Write_Str ("Astaquila");
            when Rule_Chaos_Trick => Write_Str ("Chaos Trick");
            when Rule_Sudden_Death => Write_Str ("Sudden Death");
            when Rule_Brain_Fog => Write_Str ("Brain Fog");
            when Rule_Armageddon => Write_Str ("Armageddon");
            when Rule_Limit => Write_Str ("Limit");
            when Rule_Demons_Decree => Write_Str ("Demons Decree");
            when Rule_Hangover => Write_Str ("Hangover");
            when Rule_Trick_Tax => Write_Str ("Trick Tax");
            when Rule_Femmes_Blessing => Write_Str ("Femmes Blessing");
            when Rule_Last_Call => Write_Str ("Last Call");
         end case;
      end Rule_Name;
      function ABV (D : Drink_Id) return Integer is
        (case D is
            when Drink_None => 0,
            when Drink_Hellmouth | Drink_Lucifabsinthe | Drink_Belphemead |
              Drink_Asmoretto => 1,
            when Drink_Hellquila | Drink_Satavodka | Drink_Mammotreau |
              Drink_Leviavit | Drink_Beelzebourbon => 5,
            when Drink_Water => -3,
            when Drink_Hellspirytus => 9,
            when Drink_Astaquila => Integer'Min (99, Match.Femme_Intox / 2));
      First_Item : Boolean;
   begin
      Out_Len := 0;
      Status_OK := False;
      if Seat_Id not in Seat_Id_Type or else
        (State.Connected_Mask and Shift_Left (Unsigned_8 (1), Natural (Seat_Id - 1))) = 0
      then
         return;
      end if;
      for I in 1 .. Match.Tray_Count loop
         for J in I + 1 .. Match.Tray_Count loop
            if Lineup (J) < Lineup (I) then
               Temp := Lineup (I); Lineup (I) := Lineup (J); Lineup (J) := Temp;
            end if;
         end loop;
      end loop;
      Write_Str ("{""t"":""STATE"",""turn"":"); Write_Int (Match.Turn_Number);
      Write_Str (", ""phase"":""");
      case Match.Phase is
         when Phase_Lineup_And_Change => Write_Str ("LINEUP");
         when Phase_Shuffle_And_Chemistry => Write_Str ("SHUFFLE");
         when Phase_Prep_Cards => Write_Str ("PREP_CARDS");
         when Phase_Glass_Pick => Write_Str ("P1_HOVER");
         when Phase_Resolution_And_Rules => Write_Str ("RESOLUTION_AND_RULES");
         when Phase_Match_Over => Write_Str ("MATCH_OVER");
      end case;
      Write_Str (""",""p1_hover_slot"":"); Write_Int (Match.Hover_Slot);
      Write_Str (", ""p1_intox"": ["); Write_Int (Match.Player_Intox);
      Write_Str (","); Write_Int (Match.Player_Max);
      Write_Str ("],""femme_intox"": ["); Write_Int (Match.Femme_Intox);
      Write_Str (","); Write_Int (Match.Femme_Max);
      Write_Str ("],""lineup"": [");
      for I in 1 .. Match.Tray_Count loop
         if I > 1 then Write_Str (","); end if;
         Write_Str (""""); Drink_Name (Lineup (I)); Write_Str (":");
         Write_Int (ABV (Lineup (I))); Write_Str ("""");
      end loop;
      Write_Str ("],""intuition"":""");
      if Match.Terminal_Card_Played = Card_Bell_Of_Confusion or else
        (for some R of Match.Active_Rules => R = Rule_Chaos_Trick)
      then
         Write_Str ("Jammed");
      elsif Match.Phase in Phase_Prep_Cards | Phase_Glass_Pick | Phase_Resolution_And_Rules then
         for I in 1 .. Match.Tray_Count loop
            Best := Integer'Max (Best, Match.Tray_Base_ABVs (I));
         end loop;
         for I in 1 .. Match.Tray_Count loop
            if Match.Tray_Base_ABVs (I) < Best then
               Eligible_Count := Eligible_Count + 1;
            end if;
         end loop;
         if Eligible_Count > 0 then
            Pick := Natural
              ((State.Salt xor (Unsigned_32 (Match.Turn_Number) * 16#9E37_79B1#))
               mod Unsigned_32 (Eligible_Count));
            for I in 1 .. Match.Tray_Count loop
               if Match.Tray_Base_ABVs (I) < Best then
                  if Pick = 0 then
                     Hint := I;
                     exit;
                  end if;
                  Pick := Pick - 1;
               end if;
            end loop;
         end if;
         if Hint /= 0 then
            Write_Str ("Slot "); Write_Int (Hint); Write_Str (" is NOT the strongest glass");
         end if;
      end if;
      Write_Str (""",""rule_gauge"": ["); Write_Int (Match.Rule_Gauge);
      Write_Str (",3],""active_rules"": ["); First_Item := True;
      for R of Match.Active_Rules loop
         if R /= Rule_None then
            if not First_Item then Write_Str (","); end if;
            Write_Str (""""); Rule_Name (R); Write_Str (""""); First_Item := False;
         end if;
      end loop;
      Write_Str ("],""rule_draft"": [");
      if Match.Rule_Draft_Pending then
         for I in Match.Candidate_Rules'Range loop
            if I > 1 then Write_Str (","); end if;
            Write_Str (""""); Rule_Name (Match.Candidate_Rules (I)); Write_Str ("""");
         end loop;
      end if;
      Write_Str ("],""bluff_tokens"":"); Write_Int (State.Bluff_Tokens);
      Write_Str (", ""clock_ms"":"); Write_Int (State.Clock_Ms);
      Write_Str (", ""tok"":");
      declare
         N : Unsigned_32 := Get_Seat_Token (State, Seat_Id);
         Num_Buffer : String (1 .. 10);
         First : Positive := 10;
      begin
         loop
            Num_Buffer (First) := Character'Val (Character'Pos ('0') + Natural (N mod 10));
            N := N / 10;
            exit when N = 0;
            First := First - 1;
         end loop;
         Write_Str (Num_Buffer (First .. 10));
      end;
      Write_Str (", ""crowd_votes"":[");
      for I in State.Crowd_Votes'Range loop
         if I > 1 then Write_Str (","); end if;
         Write_Int (Integer (State.Crowd_Votes (I)));
      end loop;
      Write_Str ("]}");
      if Good then Out_Len := Pos; Status_OK := True; end if;
   end Build_PvP_JSON;
end OpenReflux.PvP;
