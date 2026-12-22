package body OpenReflux.RNG is
   procedure Init (State : out RNG_State; Root_Seed : Unsigned_64; Mode : Ruleset_Mode) is
      X : Unsigned_64 := Root_Seed;
      Z : Unsigned_64;
   begin
      State.Seed32 := Unsigned_32 (Root_Seed and 16#FFFF_FFFF#);
      State.Mode := Mode;
      for S in Stream_Kind loop
         for I in 0 .. 3 loop
            X := X + 16#9E37_79B9_7F4A_7C15#;
            Z := X;
            Z := (Z xor Shift_Right (Z, 30)) * 16#BF58_476D_1CE4_E5B9#;
            Z := (Z xor Shift_Right (Z, 27)) * 16#94D0_49BB_1331_11EB#;
            State.Words (S, I) := Z xor Shift_Right (Z, 31);
         end loop;
      end loop;
   end Init;

   procedure Init (State : out RNG_State; Root_Seed : Unsigned_32; Mode : Ruleset_Mode) is
   begin
      Init (State, Unsigned_64 (Root_Seed), Mode);
   end Init;

   function Next_U64 (State : in out RNG_State; Stream : Stream_Kind) return Unsigned_64 is
      Result : constant Unsigned_64 := Rotate_Left (State.Words (Stream, 1) * 5, 7) * 9;
      T : constant Unsigned_64 := Shift_Left (State.Words (Stream, 1), 17);
   begin
      State.Words (Stream, 2) := State.Words (Stream, 2) xor State.Words (Stream, 0);
      State.Words (Stream, 3) := State.Words (Stream, 3) xor State.Words (Stream, 1);
      State.Words (Stream, 1) := State.Words (Stream, 1) xor State.Words (Stream, 2);
      State.Words (Stream, 0) := State.Words (Stream, 0) xor State.Words (Stream, 3);
      State.Words (Stream, 2) := State.Words (Stream, 2) xor T;
      State.Words (Stream, 3) := Rotate_Left (State.Words (Stream, 3), 45);
      return Result;
   end Next_U64;

   function Next_Range (State : in out RNG_State; Stream : Stream_Kind;
                        Low, High : Integer) return Integer is
      Span, Threshold, Value : Unsigned_64;
   begin
      if Low >= High then
         return Low;
      end if;
      Span := Unsigned_64 (Long_Long_Integer (High) - Long_Long_Integer (Low)) + 1;
      Threshold := (0 - Span) mod Span;
      loop
         Value := Next_U64 (State, Stream);
         exit when Value >= Threshold;
      end loop;
      return Integer (Long_Long_Integer (Low) + Long_Long_Integer (Value mod Span));
   end Next_Range;

   function Next_Percent (State : in out RNG_State; Stream : Stream_Kind) return Natural is
   begin
      return Next_Range (State, Stream, 0, 99);
   end Next_Percent;

   function Check_Bits (Data : Unsigned_32) return Unsigned_32 is
      CRC : Unsigned_32 := 0;
      Bit : Unsigned_32;
   begin
      for I in reverse 0 .. 29 loop
         Bit := (Shift_Right (Data, I) and 1) xor Shift_Right (CRC, 3);
         CRC := Shift_Left (CRC, 1) and 15;
         if Bit /= 0 then
            CRC := CRC xor 3;
         end if;
      end loop;
      return CRC and 3;
   end Check_Bits;

   procedure Encode_Seed_Code (Seed28 : Unsigned_32; Mode : Ruleset_Mode;
                               Out_Code : out Seed_Code_Str) is
      Alphabet : constant String := "0123456789ABCDEFGHJKMNPQRSTVWXYZ";
      Data : constant Unsigned_32 := Shift_Left (Seed28 and 16#0FFF_FFFF#, 2)
        or Unsigned_32 (Ruleset_Mode'Pos (Mode));
      Packed : Unsigned_32 := Shift_Left (Data, 2) or Check_Bits (Data);
   begin
      Out_Code (8) := Character'Val (0);
      for I in reverse 1 .. 7 loop
         Out_Code (I) := Alphabet (Integer (Packed and 31) + 1);
         Packed := Shift_Right (Packed, 5);
      end loop;
   end Encode_Seed_Code;

   procedure Decode_Seed_Code (Code : Seed_Code_Str; Seed28 : out Unsigned_32;
                               Mode : out Ruleset_Mode; Valid : out Boolean) is
      Alphabet : constant String := "0123456789ABCDEFGHJKMNPQRSTVWXYZ";
      Packed : Unsigned_32 := 0;
      Digit : Integer;
      Data : Unsigned_32;
   begin
      Seed28 := 0;
      Mode := Classic_101;
      Valid := False;
      if Code (8) /= Character'Val (0) then return; end if;
      for I in 1 .. 7 loop
         Digit := -1;
         for J in Alphabet'Range loop
            if Code (I) = Alphabet (J) then Digit := J - 1; exit; end if;
         end loop;
         if Digit < 0 or else (I = 1 and then Digit > 3) then return; end if;
         Packed := Shift_Left (Packed, 5) or Unsigned_32 (Digit);
      end loop;
      Data := Shift_Right (Packed, 2);
      if (Packed and 3) /= Check_Bits (Data) or else (Data and 3) > 1 then return; end if;
      Seed28 := Shift_Right (Data, 2);
      Mode := Ruleset_Mode'Val (Integer (Data and 3));
      Valid := True;
   end Decode_Seed_Code;

   procedure Reset_Bottle_Pity (Pity : out Bottle_Pity_State) is
   begin
      Pity.Miss_Streak := [others => 0];
   end Reset_Bottle_Pity;

   procedure Roll_Bottle_Weighted (State : in out RNG_State; Pity : in out Bottle_Pity_State;
                                   Eligible, Sin_V_Boost : Drink_Mask; Selected : out Drink_Id) is
      Weights : array (Drink_Id) of Natural := [others => 0];
      Total : Natural := 0;
      Pick : Natural;
      Base : Natural;
   begin
      Selected := Drink_None;
      for D in Drink_Id loop
         if Eligible (D) then
            if Sin_V_Boost (D) then Base := 200; else Base := 100; end if;
            Weights (D) := Base * (4 + Pity.Miss_Streak (D)) / 4;
            Total := Total + Weights (D);
         end if;
      end loop;
      if Total = 0 then return; end if;
      Pick := Next_Range (State, Stream_Bottles, 0, Total - 1);
      for D in Drink_Id loop
         if Eligible (D) then
            if Pick < Weights (D) then Selected := D; exit; end if;
            Pick := Pick - Weights (D);
         end if;
      end loop;
      for D in Drink_Id loop
         if Eligible (D) then
            if D = Selected then Pity.Miss_Streak (D) := 0;
            elsif Pity.Miss_Streak (D) < 255 then
               Pity.Miss_Streak (D) := Pity.Miss_Streak (D) + 1;
            end if;
         end if;
      end loop;
   end Roll_Bottle_Weighted;

   function Paid_Change_Matches_Lineup (A1, A2, A3, B1, B2, B3 : Drink_Id) return Boolean is
   begin
      for D in Drink_Id loop
         declare
            A, B : Natural := 0;
         begin
            if A1 = D then A := A + 1; end if;
            if A2 = D then A := A + 1; end if;
            if A3 = D then A := A + 1; end if;
            if B1 = D then B := B + 1; end if;
            if B2 = D then B := B + 1; end if;
            if B3 = D then B := B + 1; end if;
            if A /= B then return False; end if;
         end;
      end loop;
      return True;
   end Paid_Change_Matches_Lineup;

   procedure Init_Card_Bag (State : in out RNG_State; Bag : out Card_Bag_State) is
      J : Natural;
      Temp : Card_Id;
   begin
      Bag.Slots := [0 .. 13 => Card_Check, 14 .. 17 => Card_Double_Fist,
                    18 .. 19 => Card_Cool_Off];
      Bag.Remaining := 20;
      for I in reverse 1 .. 19 loop
         J := Next_Range (State, Stream_Cards, 0, I);
         Temp := Bag.Slots (I); Bag.Slots (I) := Bag.Slots (J); Bag.Slots (J) := Temp;
      end loop;
   end Init_Card_Bag;

   procedure Draw_Basic_Card (State : in out RNG_State; Bag : in out Card_Bag_State;
                              Card : out Card_Id) is
      J : Natural;
   begin
      if Bag.Remaining <= 4 then Init_Card_Bag (State, Bag); end if;
      J := Next_Range (State, Stream_Cards, 0, Bag.Remaining - 1);
      Card := Bag.Slots (J);
      Bag.Slots (J) := Bag.Slots (Bag.Remaining - 1);
      Bag.Slots (Bag.Remaining - 1) := Card;
      Bag.Remaining := Bag.Remaining - 1;
   end Draw_Basic_Card;

   procedure Get_Stream_Words (State : RNG_State; Stream : Stream_Kind; Words : out Stream_Words) is
   begin
      for I in Words'Range loop Words (I) := State.Words (Stream, I); end loop;
   end Get_Stream_Words;

   procedure Set_Stream_Words (State : in out RNG_State; Stream : Stream_Kind;
                               Words : Stream_Words; Valid : out Boolean) is
   begin
      Valid := (Words (0) or Words (1) or Words (2) or Words (3)) /= 0;
      if Valid then
         for I in Words'Range loop State.Words (Stream, I) := Words (I); end loop;
      end if;
   end Set_Stream_Words;

   procedure Get_Bag_Bytes (Bag : Card_Bag_State; Bytes : out Bag_Bytes) is
   begin
      Bytes (0) := Unsigned_8 (Bag.Remaining);
      for I in Bag.Slots'Range loop Bytes (I + 1) := Unsigned_8 (Card_Id'Pos (Bag.Slots (I))); end loop;
   end Get_Bag_Bytes;

   procedure Set_Bag_Bytes (Bag : in out Card_Bag_State; Bytes : Bag_Bytes; Valid : out Boolean) is
      Candidate : Card_Bag_State;
      Checks, Doubles, Cools : Natural := 0;
   begin
      Valid := False;
      if Bytes (0) > 20 then return; end if;
      Candidate.Remaining := Natural (Bytes (0));
      for I in Candidate.Slots'Range loop
         if Bytes (I + 1) > Unsigned_8 (Card_Id'Pos (Card_Id'Last)) then return; end if;
         Candidate.Slots (I) := Card_Id'Val (Natural (Bytes (I + 1)));
         if Candidate.Remaining > 0 then
            case Candidate.Slots (I) is
               when Card_Check => Checks := Checks + 1;
               when Card_Double_Fist => Doubles := Doubles + 1;
               when Card_Cool_Off => Cools := Cools + 1;
               when others => return;
            end case;
         end if;
      end loop;
      if Candidate.Remaining > 0 and then (Checks /= 14 or Doubles /= 4 or Cools /= 2) then return; end if;
      Bag := Candidate;
      Valid := True;
   end Set_Bag_Bytes;
end OpenReflux.RNG;
