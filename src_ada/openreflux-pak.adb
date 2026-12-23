with Ada.Unchecked_Conversion;
with Interfaces.C;
with System.Address_To_Access_Conversions;
with System.Storage_Elements;

package body OpenReflux.Pak is
   use type Interfaces.C.int;
   use type Interfaces.Unsigned_8;
   use type Interfaces.Unsigned_16;
   use type Interfaces.Unsigned_32;
   use type Interfaces.Unsigned_64;
   use type System.Address;
   use type System.Storage_Elements.Integer_Address;
   package Bytes is new System.Address_To_Access_Conversions (Interfaces.Unsigned_8);
   package SSE renames System.Storage_Elements;

   function Addr (Base : System.Address; Offset : U64) return System.Address is
   begin
      return SSE.To_Address (SSE.To_Integer (Base) + SSE.Integer_Address (Offset));
   end Addr;

   function Byte_At (Base : System.Address; Offset : U64) return Interfaces.Unsigned_8 is
   begin
      return Bytes.To_Pointer (Addr (Base, Offset)).all;
   end Byte_At;

   function Read_16 (Base : System.Address; Offset : U64) return U32 is
     (U32 (Byte_At (Base, Offset)) + 256 * U32 (Byte_At (Base, Offset + 1)));

   function Read_32 (Base : System.Address; Offset : U64) return U32 is
      V : U32 := 0;
   begin
      for I in 0 .. 3 loop
         V := V or Interfaces.Shift_Left (U32 (Byte_At (Base, Offset + U64 (I))), I * 8);
      end loop;
      return V;
   end Read_32;

   function Read_64 (Base : System.Address; Offset : U64) return U64 is
      V : U64 := 0;
   begin
      for I in 0 .. 7 loop
         V := V or Interfaces.Shift_Left (U64 (Byte_At (Base, Offset + U64 (I))), I * 8);
      end loop;
      return V;
   end Read_64;

   type CRC32C_Table_Type is array (0 .. 255) of U32;
   CRC32C_Table : constant CRC32C_Table_Type :=
     [16#00000000#, 16#F26B8303#, 16#E13B70F7#, 16#1350F3F4#,
      16#C79A971F#, 16#35F1141C#, 16#26A1E7E8#, 16#D4CA64EB#,
      16#8AD958CF#, 16#78B2DBCC#, 16#6BE22838#, 16#9989AB3B#,
      16#4D43CFD0#, 16#BF284CD3#, 16#AC78BF27#, 16#5E133C24#,
      16#105EC76F#, 16#E235446C#, 16#F165B798#, 16#030E349B#,
      16#D7C45070#, 16#25AFD373#, 16#36FF2087#, 16#C494A384#,
      16#9A879FA0#, 16#68EC1CA3#, 16#7BBCEF57#, 16#89D76C54#,
      16#5D1D08BF#, 16#AF768BBC#, 16#BC267848#, 16#4E4DFB4B#,
      16#20BD8EDE#, 16#D2D60DDD#, 16#C186FE29#, 16#33ED7D2A#,
      16#E72719C1#, 16#154C9AC2#, 16#061C6936#, 16#F477EA35#,
      16#AA64D611#, 16#580F5512#, 16#4B5FA6E6#, 16#B93425E5#,
      16#6DFE410E#, 16#9F95C20D#, 16#8CC531F9#, 16#7EAEB2FA#,
      16#30E349B1#, 16#C288CAB2#, 16#D1D83946#, 16#23B3BA45#,
      16#F779DEAE#, 16#05125DAD#, 16#1642AE59#, 16#E4292D5A#,
      16#BA3A117E#, 16#4851927D#, 16#5B016189#, 16#A96AE28A#,
      16#7DA08661#, 16#8FCB0562#, 16#9C9BF696#, 16#6EF07595#,
      16#417B1DBC#, 16#B3109EBF#, 16#A0406D4B#, 16#522BEE48#,
      16#86E18AA3#, 16#748A09A0#, 16#67DAFA54#, 16#95B17957#,
      16#CBA24573#, 16#39C9C670#, 16#2A993584#, 16#D8F2B687#,
      16#0C38D26C#, 16#FE53516F#, 16#ED03A29B#, 16#1F682198#,
      16#5125DAD3#, 16#A34E59D0#, 16#B01EAA24#, 16#42752927#,
      16#96BF4DCC#, 16#64D4CECF#, 16#77843D3B#, 16#85EFBE38#,
      16#DBFC821C#, 16#2997011F#, 16#3AC7F2EB#, 16#C8AC71E8#,
      16#1C661503#, 16#EE0D9600#, 16#FD5D65F4#, 16#0F36E6F7#,
      16#61C69362#, 16#93AD1061#, 16#80FDE395#, 16#72966096#,
      16#A65C047D#, 16#5437877E#, 16#4767748A#, 16#B50CF789#,
      16#EB1FCBAD#, 16#197448AE#, 16#0A24BB5A#, 16#F84F3859#,
      16#2C855CB2#, 16#DEEEDFB1#, 16#CDBE2C45#, 16#3FD5AF46#,
      16#7198540D#, 16#83F3D70E#, 16#90A324FA#, 16#62C8A7F9#,
      16#B602C312#, 16#44694011#, 16#5739B3E5#, 16#A55230E6#,
      16#FB410CC2#, 16#092A8FC1#, 16#1A7A7C35#, 16#E811FF36#,
      16#3CDB9BDD#, 16#CEB018DE#, 16#DDE0EB2A#, 16#2F8B6829#,
      16#82F63B78#, 16#709DB87B#, 16#63CD4B8F#, 16#91A6C88C#,
      16#456CAC67#, 16#B7072F64#, 16#A457DC90#, 16#563C5F93#,
      16#082F63B7#, 16#FA44E0B4#, 16#E9141340#, 16#1B7F9043#,
      16#CFB5F4A8#, 16#3DDE77AB#, 16#2E8E845F#, 16#DCE5075C#,
      16#92A8FC17#, 16#60C37F14#, 16#73938CE0#, 16#81F80FE3#,
      16#55326B08#, 16#A759E80B#, 16#B4091BFF#, 16#466298FC#,
      16#1871A4D8#, 16#EA1A27DB#, 16#F94AD42F#, 16#0B21572C#,
      16#DFEB33C7#, 16#2D80B0C4#, 16#3ED04330#, 16#CCBBC033#,
      16#A24BB5A6#, 16#502036A5#, 16#4370C551#, 16#B11B4652#,
      16#65D122B9#, 16#97BAA1BA#, 16#84EA524E#, 16#7681D14D#,
      16#2892ED69#, 16#DAF96E6A#, 16#C9A99D9E#, 16#3BC21E9D#,
      16#EF087A76#, 16#1D63F975#, 16#0E330A81#, 16#FC588982#,
      16#B21572C9#, 16#407EF1CA#, 16#532E023E#, 16#A145813D#,
      16#758FE5D6#, 16#87E466D5#, 16#94B49521#, 16#66DF1622#,
      16#38CC2A06#, 16#CAA7A905#, 16#D9F75AF1#, 16#2B9CD9F2#,
      16#FF56BD19#, 16#0D3D3E1A#, 16#1E6DCDEE#, 16#EC064EED#,
      16#C38D26C4#, 16#31E6A5C7#, 16#22B65633#, 16#D0DDD530#,
      16#0417B1DB#, 16#F67C32D8#, 16#E52CC12C#, 16#1747422F#,
      16#49547E0B#, 16#BB3FFD08#, 16#A86F0EFC#, 16#5A048DFF#,
      16#8ECEE914#, 16#7CA56A17#, 16#6FF599E3#, 16#9D9E1AE0#,
      16#D3D3E1AB#, 16#21B862A8#, 16#32E8915C#, 16#C083125F#,
      16#144976B4#, 16#E622F5B7#, 16#F5720643#, 16#07198540#,
      16#590AB964#, 16#AB613A67#, 16#B831C993#, 16#4A5A4A90#,
      16#9E902E7B#, 16#6CFBAD78#, 16#7FAB5E8C#, 16#8DC0DD8F#,
      16#E330A81A#, 16#115B2B19#, 16#020BD8ED#, 16#F0605BEE#,
      16#24AA3F05#, 16#D6C1BC06#, 16#C5914FF2#, 16#37FACCF1#,
      16#69E9F0D5#, 16#9B8273D6#, 16#88D28022#, 16#7AB90321#,
      16#AE7367CA#, 16#5C18E4C9#, 16#4F48173D#, 16#BD23943E#,
      16#F36E6F75#, 16#0105EC76#, 16#12551F82#, 16#E03E9C81#,
      16#34F4F86A#, 16#C69F7B69#, 16#D5CF889D#, 16#27A40B9E#,
      16#79B737BA#, 16#8BDCB4B9#, 16#988C474D#, 16#6AE7C44E#,
      16#BE2DA0A5#, 16#4C4623A6#, 16#5F16D052#, 16#AD7D5351#];

   function Hardware_CRC32C (Base_Addr : System.Address; Byte_Len : U64;
                             Initial : U32; Result : access U32) return Interfaces.C.int
     with Import, Convention => C, External_Name => "rfx_crc32c_hardware";

   function CRC32C (Base_Addr : System.Address; Byte_Len : U64;
                    Initial : U32 := 0) return U32 is
      C : U32 := not Initial;
      Native_Result : aliased U32;
      Pos : U64 := 0;
   begin
      if Hardware_CRC32C (Base_Addr, Byte_Len, Initial, Native_Result'Access) /= 0 then
         return Native_Result;
      end if;
      while Pos < Byte_Len loop
         C := Interfaces.Shift_Right (C, 8) xor
           CRC32C_Table (Integer ((C xor U32 (Byte_At (Base_Addr, Pos))) and 16#FF#));
         Pos := Pos + 1;
      end loop;
      return not C;
   end CRC32C;

   function Valid_Range (Offset, Size, Total : U64) return Boolean is
   begin
      return Offset >= 4096 and then Offset mod 4096 = 0
        and then Offset <= Total and then Size <= Total - Offset;
   end Valid_Range;

   function Overlap (A, A_Size, B, B_Size : U64) return Boolean is
   begin
      --  Match the format reader's ordered-region check, including empty regions.
      if A < B or else (A = B and then A_Size <= B_Size) then
         return A + A_Size > B;
      else
         return B + B_Size > A;
      end if;
   end Overlap;

   procedure Mount (State : out Pak_State; Base_Addr : System.Address;
                    Byte_Len : U64; OK : out Boolean) is
      TC, CC : U32;
      T_Off, T_Size, C_Off, C_Size : U64;
      Pos : U64;
      Crc : U32;
      N : Interfaces.Unsigned_8;
      End_Name : Boolean;
      Reel_Found : Boolean;
   begin
      State := (others => <>);
      OK := False;
      if Base_Addr = System.Null_Address or else Byte_Len < 64
        or else Byte_Len > U64 (SSE.Integer_Address'Last - SSE.To_Integer (Base_Addr))
      then
         return;
      end if;
      if Byte_At (Base_Addr, 0) /= 82 or else Byte_At (Base_Addr, 1) /= 80
        or else Byte_At (Base_Addr, 2) /= 75 or else Byte_At (Base_Addr, 3) /= 49
        or else Read_32 (Base_Addr, 4) /= 1
        or else (Read_32 (Base_Addr, 8) and not U32 (7)) /= 0
        or else Read_64 (Base_Addr, 48) /= Byte_Len
        or else Read_64 (Base_Addr, 56) /= 0 or else Byte_Len mod 4096 /= 0
      then
         return;
      end if;
      TC := Read_32 (Base_Addr, 12);
      CC := Read_32 (Base_Addr, 40);
      if TC = 0 or else TC > Max_Entries or else CC > Max_Cues then
         return;
      end if;
      T_Off := Read_64 (Base_Addr, 16);
      T_Size := Read_64 (Base_Addr, 24);
      C_Off := Read_64 (Base_Addr, 32);
      C_Size := U64 (CC) * 64;
      if T_Size /= U64 (TC) * 64
        or else not Valid_Range (T_Off, T_Size, Byte_Len)
        or else not Valid_Range (C_Off, C_Size, Byte_Len)
        or else Overlap (T_Off, T_Size, C_Off, C_Size)
      then
         return;
      end if;
      Crc := CRC32C (Addr (Base_Addr, T_Off), T_Size);
      Crc := CRC32C (Addr (Base_Addr, C_Off), C_Size, Crc);
      if Crc /= Read_32 (Base_Addr, 44) then
         return;
      end if;
      State.Entry_Count := Natural (TC);
      State.Cue_Count := Natural (CC);
      for I in 1 .. State.Entry_Count loop
         Pos := T_Off + U64 (I - 1) * 64;
         State.Entries (I) := (Kind => Read_32 (Base_Addr, Pos),
           Id => Read_32 (Base_Addr, Pos + 4), Offset => Read_64 (Base_Addr, Pos + 8),
           Size => Read_64 (Base_Addr, Pos + 16), P0 => Read_32 (Base_Addr, Pos + 24),
           P1 => Read_32 (Base_Addr, Pos + 28), CRC => Read_32 (Base_Addr, Pos + 32));
         if State.Entries (I).Kind not in 1 .. 67 or else State.Entries (I).Size = 0
           or else not Valid_Range (State.Entries (I).Offset, State.Entries (I).Size, Byte_Len)
           or else Overlap (State.Entries (I).Offset, State.Entries (I).Size, T_Off, T_Size)
           or else Overlap (State.Entries (I).Offset, State.Entries (I).Size, C_Off, C_Size)
         then
            return;
         end if;
         End_Name := False;
         for J in 0 .. 27 loop
            N := Byte_At (Base_Addr, Pos + 36 + U64 (J));
            if N = 0 then
               if J = 0 then
                  return;
               end if;
               End_Name := True;
            elsif End_Name or else N < 32 or else N > 126 then
               return;
            end if;
         end loop;
         for J in 1 .. I - 1 loop
            if (State.Entries (I).Kind = State.Entries (J).Kind
                and then State.Entries (I).Id = State.Entries (J).Id)
              or else Overlap (State.Entries (I).Offset, State.Entries (I).Size,
                               State.Entries (J).Offset, State.Entries (J).Size)
            then
               return;
            end if;
         end loop;
         if CRC32C (Addr (Base_Addr, State.Entries (I).Offset), State.Entries (I).Size)
           /= State.Entries (I).CRC
         then
            return;
         end if;
      end loop;
      for I in 1 .. State.Cue_Count loop
         Pos := C_Off + U64 (I - 1) * 64;
         State.Cues (I) := (Reel_Id => Read_32 (Base_Addr, Pos),
           Clip_Id => Read_32 (Base_Addr, Pos + 4), Start_PTS => Read_64 (Base_Addr, Pos + 8),
           Outcome_PTS => Read_64 (Base_Addr, Pos + 16), End_PTS => Read_64 (Base_Addr, Pos + 24),
           Sps_Pps_Offset => Read_64 (Base_Addr, Pos + 32),
           Idr_Nal_Offset => Read_64 (Base_Addr, Pos + 40),
           End_Byte_Offset => Read_64 (Base_Addr, Pos + 48), Flags => Read_32 (Base_Addr, Pos + 56));
         if Read_32 (Base_Addr, Pos + 60) /= 0 or else (State.Cues (I).Flags and not U32 (1)) /= 0
           or else State.Cues (I).Clip_Id = 0
           or else State.Cues (I).Start_PTS > State.Cues (I).Outcome_PTS
           or else State.Cues (I).Outcome_PTS >= State.Cues (I).End_PTS
           or else State.Cues (I).Sps_Pps_Offset >= State.Cues (I).Idr_Nal_Offset
           or else State.Cues (I).Idr_Nal_Offset >= State.Cues (I).End_Byte_Offset
         then
            return;
         end if;
         for J in 1 .. I - 1 loop
            if State.Cues (I).Reel_Id = State.Cues (J).Reel_Id
              and then (State.Cues (I).Clip_Id = State.Cues (J).Clip_Id
                        or else State.Cues (I).Start_PTS = State.Cues (J).Start_PTS)
            then
               return;
            end if;
         end loop;
         Reel_Found := False;
         for J in 1 .. State.Entry_Count loop
            if State.Entries (J).Kind = 1 and then State.Entries (J).Id = State.Cues (I).Reel_Id
              and then State.Cues (I).End_Byte_Offset <= State.Entries (J).Size
            then
               Reel_Found := True;
            end if;
         end loop;
         if not Reel_Found then
            return;
         end if;
      end loop;
      State.Base := Base_Addr;
      State.Length := Byte_Len;
      State.Mounted := True;
      OK := True;
   end Mount;

   procedure Lookup_Cue (State : Pak_State; Reel_Id, Clip_Id : U32;
                         Found : out Boolean; Cue : out Video_Cue) is
   begin
      Found := False;
      Cue := (others => <>);
      if State.Mounted then
         for I in 1 .. State.Cue_Count loop
            if State.Cues (I).Reel_Id = Reel_Id and then State.Cues (I).Clip_Id = Clip_Id then
               Cue := State.Cues (I);
               Found := True;
               return;
            end if;
         end loop;
      end if;
   end Lookup_Cue;

   procedure Lookup_Asset (State : Pak_State; Kind, Asset_Id : U32;
                           Found : out Boolean; Offset, Size : out U64;
                           P0, P1 : out U32) is
   begin
      Found := False;
      Offset := 0; Size := 0; P0 := 0; P1 := 0;
      if State.Mounted then
         for I in 1 .. State.Entry_Count loop
            if State.Entries (I).Kind = Kind and then State.Entries (I).Id = Asset_Id then
               Offset := State.Entries (I).Offset; Size := State.Entries (I).Size;
               P0 := State.Entries (I).P0; P1 := State.Entries (I).P1;
               Found := True;
               return;
            end if;
         end loop;
      end if;
   end Lookup_Asset;

   function Read_Ending_Catalog (State : Pak_State) return Ending_Catalog is
      Start, Size : U64;
      P0, P1 : U32;
      Found : Boolean;
      Result : Ending_Catalog;
      function Half (Offset : U64) return Interfaces.Unsigned_16 is
        (Interfaces.Unsigned_16 (U32 (Byte_At (State.Base, Offset)) +
           256 * U32 (Byte_At (State.Base, Offset + 1))));
   begin
      Lookup_Asset (State, 55, 0, Found, Start, Size, P0, P1);
      if not Found or else Size < 8 or else Read_32 (State.Base, Start) /= 16#3153_4E45#
        or else Half (Start + 4) /= 11
      then
         return (others => <>);
      end if;
      Result.Total_Pages := Half (Start + 6);
      if Result.Total_Pages not in 1 .. 512
        or else Size /= 184 + 16 * U64 (Result.Total_Pages)
      then
         return (others => <>);
      end if;
      for I in Ending_Count_Index loop
         declare
            Pos : constant U64 := Start + 8 + 16 * U64 (I - Ending_Count_Index'First);
            Header : Ending_Header renames Result.Headers (I);
         begin
            Header := (UE_Index => Byte_At (State.Base, Pos),
                       Heading_Kind => Byte_At (State.Base, Pos + 1),
                       First_Page => Half (Pos + 2), Page_Count => Half (Pos + 4),
                       Title_Line => Half (Pos + 6), Call_Line => Half (Pos + 8),
                       Call_Voice => Half (Pos + 10), Heading_Line => Half (Pos + 12));
            if Header.UE_Index > 10 or else Header.Heading_Kind > 3
              or else Header.Page_Count = 0
              or else U32 (Header.First_Page) + U32 (Header.Page_Count) > U32 (Result.Total_Pages)
              or else Half (Pos + 14) /= 0
            then
               return (others => <>);
            end if;
         end;
      end loop;
      Result.Offset := Start;
      Result.Count := 11;
      return Result;
   end Read_Ending_Catalog;

   function Read_Ending_Page (State : Pak_State; Catalog : Ending_Catalog;
                              Page_Index : Interfaces.Unsigned_16) return Ending_Page is
      Pos : U64;
      function Half (Offset : U64) return Interfaces.Unsigned_16 is
        (Interfaces.Unsigned_16 (U32 (Byte_At (State.Base, Offset)) +
           256 * U32 (Byte_At (State.Base, Offset + 1))));
   begin
      if Catalog.Count = 0 or else Page_Index >= Catalog.Total_Pages then
         return (others => <>);
      end if;
      Pos := Catalog.Offset + 184 + 16 * U64 (Page_Index);
      return (Panel_Id => Half (Pos), Video_Reel => Byte_At (State.Base, Pos + 2),
              Flags => Byte_At (State.Base, Pos + 3), Video_Clip => Half (Pos + 4),
              Line_Id => Half (Pos + 6), Voice_Id => Half (Pos + 8),
              Ticks => Half (Pos + 10), Bgm_Id => Half (Pos + 12),
              Sfx_Id => Byte_At (State.Base, Pos + 14),
              Caption_Y_Pct => Byte_At (State.Base, Pos + 15));
   end Read_Ending_Page;

   function Read_Key_Prayers (State : Pak_State) return Key_Prayers is
      Start, Size : U64;
      P0, P1 : U32;
      Found : Boolean;
      Prayers : Key_Prayers;
   begin
      Lookup_Asset (State, 49, 0, Found, Start, Size, P0, P1);
      if not Found or else P0 /= 0 or else P1 /= 0 or else Size not in 8 | 12 then return Prayers; end if;
      if (Size = 8 and then (Read_32 (State.Base, Start) /= 16#3152_504B#
            or else Byte_At (State.Base, Start + 6) /= 0 or else Byte_At (State.Base, Start + 7) /= 0))
        or else (Size = 12 and then Read_32 (State.Base, Start) /= 16#3252_504B#)
      then
         return Prayers;
      end if;
      for Key in Story_Key loop
         declare
            Delay_Ticks : constant U32 := U32 (Byte_At (State.Base, Start + 3 + U64 (Key)));
            Cue : Video_Cue;
         begin
            Lookup_Cue (State, Soul_Reel, U32 (Key) + 1, Found, Cue);
            if not Found or else Cue.Flags /= 0 or else Cue.End_PTS <= Cue.Start_PTS
              or else Cue.End_PTS - Cue.Start_PTS > 10_000_000 or else Delay_Ticks not in 3 .. 60
            then
               return [others => (others => <>)];
            end if;
            declare
               Ticks : constant U32 := U32 (((Cue.End_PTS - Cue.Start_PTS) * 60 + 999_999) / 1_000_000);
            begin
               if Ticks <= Delay_Ticks then return [others => (others => <>)]; end if;
               Prayers (Key) := (Ticks, Delay_Ticks);
            end;
         end;
      end loop;
      return Prayers;
   end Read_Key_Prayers;

   function Read_Key_Reveal (State : Pak_State) return Key_Reveal_Info is
      Start, Size : U64;
      P0, P1 : U32;
      Found : Boolean;
      Cue : Video_Cue;
   begin
      Lookup_Asset (State, 49, 0, Found, Start, Size, P0, P1);
      if not Found or else Size /= 12 or else P0 /= 0 or else P1 /= 0
        or else Read_32 (State.Base, Start) /= 16#3252_504B#
        or else Byte_At (State.Base, Start + 10) /= 0 or else Byte_At (State.Base, Start + 11) /= 0
      then
         return (others => <>);
      end if;
      Lookup_Cue (State, Soul_Reel, Key_Reveal_Clip, Found, Cue);
      if not Found or else Cue.Flags /= 0 or else Cue.End_PTS <= Cue.Start_PTS then return (others => <>); end if;
      declare
         Sound_Delay : constant U32 := U32 (Byte_At (State.Base, Start + 6));
         Cue_Delay : constant U32 := U32 (Byte_At (State.Base, Start + 7));
         Picture_Tick : constant U32 := U32 (Byte_At (State.Base, Start + 8));
         Picture_Fade : constant U32 := U32 (Byte_At (State.Base, Start + 9));
      begin
         if Sound_Delay not in 1 .. 120 or else Cue_Delay <= Sound_Delay or else Cue_Delay > 150
           or else Picture_Tick = 0 or else Picture_Fade = 0
           or else Cue.End_PTS - Cue.Start_PTS <= U64 (Picture_Tick) * 1_000_000 / 60
         then
            return (others => <>);
         end if;
         return (Cue_Delay, Sound_Delay, Picture_Tick, Picture_Fade);
      end;
   end Read_Key_Reveal;

   function Read_Key_Talk (State : Pak_State) return Key_Talk is
      Start, Size, Caption_Start, Caption_Size : U64;
      P0, P1 : U32;
      Found : Boolean;
      Result : Key_Talk;
      function To_Float is new Ada.Unchecked_Conversion (U32, Float);
      function Byte (Offset : U64) return Interfaces.Unsigned_8 is
        (Byte_At (State.Base, Start + Offset));
   begin
      Lookup_Asset (State, 11, 0, Found, Caption_Start, Caption_Size, P0, P1);
      if not Found or else Caption_Size < 8 or else Read_32 (State.Base, Caption_Start) /= 16#3152_4442# then
         return (others => <>);
      end if;
      Lookup_Asset (State, 50, 0, Found, Start, Size, P0, P1);
      if not Found or else P0 /= 0 or else P1 /= 0 or else Size < 8 then
         return (others => <>);
      end if;
      declare
         Signature : constant U32 := Read_32 (State.Base, Start);
         Has_Intro : constant Boolean := Signature = 16#324C_444B#;
         Header : constant U64 := (if Has_Intro then 28 else 8);
         Lines : constant Interfaces.Unsigned_8 := Byte_At (State.Base, Caption_Start + 5);
         Count : constant Interfaces.Unsigned_8 := Byte (4);
         Gold : constant Interfaces.Unsigned_8 := Byte (6);
      begin
         if (not Has_Intro and then Signature /= 16#314C_444B#) or else Byte (5) /= 1
           or else Gold <= 1 or else Count <= Gold or else Count > Key_Talk_Index'Last
           or else Byte (7) /= 0 or else Size /= Header + U64 (Count) * 5
         then
            return (others => <>);
         end if;
         if Has_Intro then
            declare
               Intro renames Result.Intro;
            begin
               Intro := (To_Float (Read_32 (State.Base, Start + 8)),
                         To_Float (Read_32 (State.Base, Start + 12)),
                         To_Float (Read_32 (State.Base, Start + 16)),
                         To_Float (Read_32 (State.Base, Start + 20)),
                         U32 (Byte (24)), U32 (Byte (25)), U32 (Byte (26)));
               if not (Intro.X in -16.0 .. 16.0 and then Intro.Z in -16.0 .. 16.0
                        and then Intro.Yaw in -3.141593 .. 3.141593 and then Intro.Pitch in -1.570797 .. 1.570797
                        and then Intro.Fade_Out in 3 .. 120 and then Intro.Hold in 3 .. 120
                        and then Intro.Fade_In in 3 .. 120 and then Byte (27) = 0)
               then
                  return (others => <>);
               end if;
            end;
         end if;
         for I in Key_Talk_Index range 1 .. Count loop
            declare
               Offset : constant U64 := Header + (U64 (I) - 1) * 5;
               Line : constant Interfaces.Unsigned_8 := Byte (Offset);
               First : constant Interfaces.Unsigned_8 := Byte (Offset + 1);
               Second : constant Interfaces.Unsigned_8 := Byte (Offset + 2);
               Next_Row : constant Interfaces.Unsigned_8 := Byte (Offset + 3);
               Alternate : constant Interfaces.Unsigned_8 := Byte (Offset + 4);
               Last : constant Key_Talk_Index := (if I < Gold then Gold - 1 else Count);
            begin
               if (Next_Row /= 0 and then Next_Row not in I + 1 .. Last)
                 or else (if Line = 0 then First not in 1 .. Lines or else Second not in 1 .. Lines
                          or else Next_Row = 0 or else Alternate not in I + 1 .. Last or else I in 1 | Gold
                          else Line > Lines or else First /= 0 or else Second /= 0 or else Alternate /= 0)
               then
                  return (others => <>);
               end if;
               Result.Rows (I) := (Line, First, Second, Next_Row, Alternate);
            end;
         end loop;
         Result.First := [1, Gold];
      end;
      return Result;
   end Read_Key_Talk;

   function Read_Bar_Keys (State : Pak_State) return Bar_Keys is
      Start, Size : U64;
      P0, P1 : U32;
      Found : Boolean;
      Keys : Bar_Keys;
   begin
      Lookup_Asset (State, 48, 0, Found, Start, Size, P0, P1);
      if not Found or else P0 /= 0 or else P1 /= 0 or else Size /= 12
        or else Read_32 (State.Base, Start) /= 16#3146_4F4B#
      then
         return Keys;
      end if;
      for Key in Story_Key loop
         declare
            Offset : constant U64 := Start + 4 * U64 (Key);
            Wins : constant Natural := Natural (Byte_At (State.Base, Offset + 1));
            Hand_Bonus : constant Natural := Natural (Byte_At (State.Base, Offset + 2));
         begin
            if Natural (Byte_At (State.Base, Offset)) /= Key or else Wins not in 1 .. 12
              or else Hand_Bonus not in 1 .. 3 or else Byte_At (State.Base, Offset + 3) /= 0
            then
               return [others => (others => <>)];
            end if;
            Keys (Key) := (Wins, Hand_Bonus);
         end;
      end loop;
      return Keys;
   end Read_Bar_Keys;

   function Read_Paintings (State : Pak_State) return Painting_Catalog is
      Items : Painting_Catalog;
      Start, Size : U64;
      P0, P1 : U32;
      Last : U32 := 0;
      Found : Boolean;
      Cue : Video_Cue;
   begin
      Lookup_Asset (State, 46, 0, Found, Start, Size, P0, P1);
      if not Found or else P0 /= 0 or else P1 /= 0 or else Size < 8
        or else Read_32 (State.Base, Start) /= 16#3154_4E50# or else Byte_At (State.Base, Start + 7) /= 0
      then
         return Items;
      end if;
      for I in Painting_Index loop
         declare
            Count : constant U32 := U32 (Byte_At (State.Base, Start + 3 + U64 (I)));
         begin
            Lookup_Cue (State, Painting_Reel, U32 (I), Found, Cue);
            if not Found or else (Cue.Flags and 1) = 0 or else Count = 0
              or else Last + Count > U32 (Painting_Line'Last)
            then
               return [others => (others => <>)];
            end if;
            Items (I) := (Painting_Line (Last + 1), Painting_Line (Last + Count));
            Last := Last + Count;
         end;
      end loop;
      if Size /= 8 + 2 * U64 (Last) then return [others => (others => <>)]; end if;
      for I in 0 .. U64 (Last) - 1 loop
         declare
            Offset : constant U64 := Start + 8 + 2 * I;
            Position : constant Natural := Natural (Byte_At (State.Base, Offset)) +
              256 * Natural (Byte_At (State.Base, Offset + 1));
         begin
            if Position not in 200 .. 800 then return [others => (others => <>)]; end if;
         end;
      end loop;
      Lookup_Asset (State, 4, Painting_Music, Found, Start, Size, P0, P1);
      if not Found or else P0 /= 48_000 or else P1 /= 2 or else Size mod 4 /= 0 then
         return [others => (others => <>)];
      end if;
      return Items;
   end Read_Paintings;

   function Read_Player_Levels (State : Pak_State) return Player_Levels is
      Start, Size : U64;
      P0, P1 : U32;
      Found : Boolean;
      Levels : Player_Levels;
      Row_Size : constant := 8;
      function Byte (Offset : U64) return Natural is (Natural (Byte_At (State.Base, Start + Offset)));
   begin
      Lookup_Asset (State, 29, 0, Found, Start, Size, P0, P1);
      if not Found or else P0 /= 0 or else P1 /= 0 or else Size /= 8 + Row_Size * Levels'Length
        or else Read_32 (State.Base, Start) /= 16#3156_4C50#
        or else Read_32 (State.Base, Start + 4) /= Levels'Length
      then
         return [others => <>];
      end if;
      for Level in Player_Lvl loop
         declare
            Offset : constant U64 := 8 + Row_Size * U64 (Level - Player_Lvl'First);
            Straight : constant U32 := U32 (Byte (Offset) + 256 * Byte (Offset + 1));
            Strong : constant U32 := U32 (Byte (Offset + 2) + 256 * Byte (Offset + 3));
            Alcohol : constant Natural := Byte (Offset + 4);
            Hand : constant Natural := Byte (Offset + 5);
         begin
            if Alcohol = 0 or else Hand not in Hand_Slot
              or else Byte (Offset + 6) /= 0 or else Byte (Offset + 7) /= 0
              or else (if Level = Player_Lvl'First then Straight /= 0 or else Strong /= 0
                       else Straight = 0 or else Strong = 0)
            then
               return [others => <>];
            end if;
            Levels (Level) := (Straight, Strong, Alcohol, Hand);
         end;
      end loop;
      return Levels;
   end Read_Player_Levels;

   function Read_Hand_Timing (State : Pak_State) return Hand_Timing is
      Result : Hand_Timing;
      Offset, Size : U64;
      P0, P1 : U32;
      Found : Boolean;
      Strong_Min : Natural;
   begin
      Lookup_Asset (State, 10, 0, Found, Offset, Size, P0, P1);
      if not Found or else P0 /= 0 or else P1 /= 0 or else Size < 12
        or else Read_32 (State.Base, Offset) /= 16#3150_4850#
      then
         return (others => <>);
      end if;
      Result.FPS := U32 (Byte_At (State.Base, Offset + 4));
      Result.Hold_Ticks := U32 (Byte_At (State.Base, Offset + 5));
      Result.Sound_Ticks := U32 (Byte_At (State.Base, Offset + 6));
      Result.Alcohol_Ticks := U32 (Byte_At (State.Base, Offset + 7));
      Result.Toast_Count := U32 (Byte_At (State.Base, Offset + 8));
      Result.Drink_Count := U32 (Byte_At (State.Base, Offset + 9));
      Strong_Min := Natural (Byte_At (State.Base, Offset + 10));
      if Result.FPS not in 1 .. 60 or else Result.Hold_Ticks not in 1 .. 120
        or else Result.Toast_Count not in 1 .. 64 or else Result.Drink_Count not in 1 .. 64
        or else Result.Sound_Ticks = 0 or else Result.Alcohol_Ticks < Result.Sound_Ticks
        or else Result.Alcohol_Ticks * Result.FPS >= Result.Drink_Count * 60
        or else Strong_Min not in 1 .. 64 or else Byte_At (State.Base, Offset + 11) /= 0
        or else Size /= 12 + U64 (Result.Toast_Count + Result.Drink_Count)
      then
         return (others => <>);
      end if;
      Result.Strong_Min := Strong_Min;
      for I in 0 .. Natural (Result.Toast_Count) - 1 loop
         Result.Toast (I) := Byte_At (State.Base, Offset + 12 + U64 (I));
         if Result.Toast (I) >= 7 then return (others => <>); end if;
      end loop;
      for I in 0 .. Natural (Result.Drink_Count) - 1 loop
         Result.Drink (I) := Byte_At (State.Base, Offset + 12 + U64 (Result.Toast_Count) + U64 (I));
         if Result.Drink (I) >= 12 then return (others => <>); end if;
      end loop;
      return Result;
   end Read_Hand_Timing;

   function Read_Soul_Acquisition (State : Pak_State) return Soul_Acquisition is
      Start, Size, Duration : U64;
      P0, P1 : U32;
      Found : Boolean;
      Cue : Video_Cue;
      Result : Soul_Acquisition;
   begin
      Lookup_Asset (State, 44, 0, Found, Start, Size, P0, P1);
      if not Found or else P0 /= 0 or else P1 /= 0 or else Size /= 8
        or else Read_32 (State.Base, Start) /= 16#3151_4153#
        or else Byte_At (State.Base, Start + 7) /= 0
      then
         return (others => <>);
      end if;
      Lookup_Cue (State, Soul_Reel, Soul_Prayer, Found, Cue);
      if not Found or else Cue.Flags /= 0 or else Cue.End_PTS <= Cue.Start_PTS then
         return (others => <>);
      end if;
      Duration := Cue.End_PTS - Cue.Start_PTS;
      if Duration > 10_000_000 then return (others => <>); end if;
      Result.Prayer_Ticks := U32 ((Duration * 60 + 999_999) / 1_000_000);
      Result.Frames := U32 (Byte_At (State.Base, Start + 4));
      Result.Sip_Tick := U32 (Byte_At (State.Base, Start + 5));
      Result.Result_Tick := U32 (Byte_At (State.Base, Start + 6));
      if Result.Frames not in 1 .. 64 or else Result.Sip_Tick not in 1 .. 60
        or else Result.Result_Tick <= Result.Sip_Tick or else Result.Result_Tick > 240
      then
         return (others => <>);
      end if;
      return Result;
   end Read_Soul_Acquisition;

   function Select_Bar_Exchange
     (State : Pak_State; Level, Table_Level, Flags : Interfaces.Unsigned_8;
      Entropy : U64) return Bar_Exchange
   is
      Start, Size, Exchange_Offset : U64;
      P0, P1 : U32;
      Case_Count, Line_Count, Exchange_Count : U64;
      Found : Boolean;
      function Byte (Offset : U64) return Interfaces.Unsigned_8 is
        (Byte_At (State.Base, Start + Offset));
      function Short (Offset : U64) return U64 is
        (U64 (Byte (Offset)) + 256 * U64 (Byte (Offset + 1)));
   begin
      Lookup_Asset (State, 11, 0, Found, Start, Size, P0, P1);
      if not Found or else P0 /= 0 or else P1 /= 0 or else Size < 8
        or else Read_32 (State.Base, Start) /= 16#3152_4442#
      then
         return (others => <>);
      end if;
      Case_Count := U64 (Byte (4));
      Line_Count := U64 (Byte (5));
      Exchange_Count := Short (6);
      if Case_Count not in 1 .. 32 or else Line_Count = 0 or else Exchange_Count = 0
        or else Size /= 8 + Case_Count * 8 + Exchange_Count * 2
      then
         return (others => <>);
      end if;
      Exchange_Offset := 8 + Case_Count * 8;
      for I in U64 range 0 .. Case_Count - 1 loop
         declare
            Branch : constant U64 := 8 + I * 8;
            Required : constant Interfaces.Unsigned_8 := Byte (Branch + 2);
            Excluded : constant Interfaces.Unsigned_8 := Byte (Branch + 3);
            First : constant U64 := Short (Branch + 4);
            Count : constant U64 := Short (Branch + 6);
         begin
            if (Byte (Branch) = 0 or else Byte (Branch) = Level)
              and then Table_Level >= Byte (Branch + 1)
              and then (Flags and Required) = Required and then (Flags and Excluded) = 0
            then
               if Count = 0 or else First + Count > Exchange_Count then return (others => <>); end if;
               declare
                  Entry_Offset : constant U64 := Exchange_Offset + 2 * (First + Entropy mod Count);
                  A : constant Interfaces.Unsigned_8 := Byte (Entry_Offset);
                  B : constant Interfaces.Unsigned_8 := Byte (Entry_Offset + 1);
               begin
                  if A > 0 and then U64 (A) <= Line_Count and then B > 0 and then U64 (B) <= Line_Count then
                     return (First => A, Second => B);
                  end if;
                  return (others => <>);
               end;
            end if;
         end;
      end loop;
      return (others => <>);
   end Select_Bar_Exchange;

   function Bar_Motion_Clip (State : Pak_State; Line : Interfaces.Unsigned_8) return U32 is
      Start, Size, Count, Offset : U64;
      P0, P1, Clip : U32;
      Cue : Video_Cue;
      Found : Boolean;
   begin
      if Line = 0 then return 0; end if;
      Lookup_Asset (State, 14, 0, Found, Start, Size, P0, P1);
      if not Found or else P0 /= 0 or else P1 /= 0 or else Size < 8
        or else Read_32 (State.Base, Start) /= 16#314D_4442#
      then
         return 0;
      end if;
      Count := U64 (Byte_At (State.Base, Start + 4));
      if Byte_At (State.Base, Start + 5) /= 0 or else Byte_At (State.Base, Start + 6) /= 0
        or else Byte_At (State.Base, Start + 7) /= 0 or else Size /= 8 + Count * 2
        or else U64 (Line) > Count
      then
         return 0;
      end if;
      Offset := Start + 8 + (U64 (Line) - 1) * 2;
      Clip := U32 (Byte_At (State.Base, Offset)) + 256 * U32 (Byte_At (State.Base, Offset + 1));
      Lookup_Cue (State, Bar_Reel, Clip, Found, Cue);
      return (if Found and then (Cue.Flags and 1) /= 0 then Clip else 0);
   end Bar_Motion_Clip;

   function Battle_Stem (State : Pak_State; Level, Alcohol, Fallback : U32) return U32 is
      -- The packer places a level's variations in a block ordered by minimum alcohol.
      First : constant U32 := 16#1_0000# + Level * 256;
      Last  : constant U32 := First + U32'Min (255, Alcohol);
      Best  : U32 := 0;
   begin
      if State.Mounted then
         for I in 1 .. State.Entry_Count loop
            if State.Entries (I).Kind = 4 and then State.Entries (I).Id in First .. Last then
               Best := U32'Max (Best, State.Entries (I).Id);
            end if;
         end loop;
      end if;
      return (if Best /= 0 then Best else Fallback);
   end Battle_Stem;

   function Search_Stem (State : Pak_State; Level, Fallback : U32) return U32 is
      Id : constant U32 := 16#2_0000# + Level;
      Found : Boolean;
      Offset, Size : U64;
      Rate, Channels : U32;
   begin
      Lookup_Asset (State, 4, Id, Found, Offset, Size, Rate, Channels);
      return (if Found then Id else Fallback);
   end Search_Stem;

   function Read_Prologue_Walk (State : Pak_State) return Prologue_Walk is
      Start, Size : U64;
      Width, Height : U32;
      Found : Boolean;
      function Half (Offset : U64) return U32 is
        (U32 (Byte_At (State.Base, Offset)) + 256 * U32 (Byte_At (State.Base, Offset + 1)));
   begin
      Lookup_Asset (State, 23, 0, Found, Start, Size, Width, Height);
      if not Found or else Width not in 1 .. 3584 or else Height not in 1 .. 2048
        or else Size /= 104 + 16 * U64 ((Width + 3) / 4) * U64 ((Height + 3) / 4)
        or else Read_32 (State.Base, Start) /= 16#314C_5750#
      then
         return (others => <>);
      end if;
      declare
         type Fields is array (0 .. 12) of Float with Component_Size => 32;
         Values : Fields with Import, Address => Addr (State.Base, Start + 4);
         Row : constant Interfaces.Unsigned_8 := Byte_At (State.Base, Start + 95);
         Frames : constant Interfaces.Unsigned_8 := Byte_At (State.Base, Start + 94);
         Ticks : constant U32 := Half (Start + 96);
      begin
         if (for some Element of Values => Element not in -20.0 .. 20.0) or else
           Values (5) >= Values (6) or else Values (7) >= Values (8) or else
           Values (9) >= Values (10) or else Values (11) >= Values (12) or else
           Row not in 1 .. 120 or else Frames not in 1 .. 64 or else Ticks not in 1 .. 360
         then
            return (others => <>);
         end if;
         return (Enabled => True, X => Values (0), Y => Values (1), Z => Values (2),
                 Yaw => Values (3), Pitch => Values (4),
                 Trigger => [Values (5), Values (6), Values (7), Values (8)],
                 Wall => [Values (9), Values (10), Values (11), Values (12)],
                 Wave_Row => Row, Wave_Frames => Frames, Wave_Ticks => Ticks);
      end;
   end Read_Prologue_Walk;

   function Read_Prologue_Page (State : Pak_State; Info : Prologue_Info;
                                Row : Interfaces.Unsigned_8) return Prologue_Page is
      Start, Style : U64;
      function Half (Offset : U64) return U32 is
        (U32 (Byte_At (State.Base, Offset)) + 256 * U32 (Byte_At (State.Base, Offset + 1)));
   begin
      if Row = 0 or else Row > Info.Total then return (others => <>); end if;
      Start := Info.Offset + 8 + (if Info.Transitions then 12 else 8) * (U64 (Row) - 1);
      Style := Info.Presentation + 12 + 2 * (U64 (Row) - 1);
      return (Clip => Half (Start), Line => Byte_At (State.Base, Start + 2),
              Voice => Byte_At (State.Base, Start + 3) = 1,
              Ticks => Half (Start + 4), Stem => Half (Start + 6),
              Sounds => (if Info.Transitions then Interfaces.Unsigned_16 (Half (Start + 8)) else 0),
              Blackout => (if Info.Transitions then Byte_At (State.Base, Start + 10) else 0),
              Fade_Ticks => (if Info.Transitions then Byte_At (State.Base, Start + 11) else 0),
              Reveal_Ticks => (if Info.Presentation /= 0 then Byte_At (State.Base, Style + 1) else 0),
              Comic => Info.Presentation /= 0 and then Byte_At (State.Base, Style) = 1);
   end Read_Prologue_Page;

   function Read_Prologue (State : Pak_State) return Prologue_Info is
      Start, Size : U64;
      P0, P1 : U32;
      Found : Boolean;
      Info : Prologue_Info;
      Lines : Interfaces.Unsigned_8;
      Cue : Video_Cue;
   begin
      Lookup_Asset (State, 20, 0, Found, Start, Size, P0, P1);
      if not Found or else P0 /= 0 or else P1 /= 0 or else Size < 8
        or else Read_32 (State.Base, Start) not in 16#314C_5250# | 16#324C_5250#
      then
         return Info;
      end if;
      Info := (Total => Byte_At (State.Base, Start + 4), First_End => Byte_At (State.Base, Start + 5),
               Offset => Start, Presentation => 0, Transitions => Read_32 (State.Base, Start) = 16#324C_5250#);
      Lines := Byte_At (State.Base, Start + 6);
      if Info.Total not in 2 .. 120 or else Info.First_End = 0 or else Info.First_End >= Info.Total
        or else Lines not in 1 .. 31 or else Byte_At (State.Base, Start + 7) /= 0
        or else Size /= 8 + (if Info.Transitions then 12 else 8) * U64 (Info.Total)
      then
         return (others => <>);
      end if;
      Lookup_Asset (State, 26, 0, Found, Start, Size, P0, P1);
      if Found then
         if P0 /= 0 or else P1 /= 0 or else Size /= 12 + 2 * U64 (Info.Total)
           or else Read_32 (State.Base, Start) /= 16#3150_4350#
           or else Byte_At (State.Base, Start + 4) /= Info.Total
         then
            return (others => <>);
         end if;
         Info.Presentation := Start;
      end if;
      for Row in 1 .. Info.Total loop
         declare
            Page : constant Prologue_Page := Read_Prologue_Page (State, Info, Row);
         begin
            if Page.Line > Lines or else (Page.Line = 0 and then Page.Voice)
              or else Page.Blackout not in 0 | 255 or else Page.Fade_Ticks > 240
              or else Page.Reveal_Ticks > 180 or else (Page.Line = 0 and then Page.Reveal_Ticks /= 0)
              or else Page.Clip not in 0 | 120 .. 139 or else Page.Stem not in 0 | 33 | 36 .. 39
            then
               return (others => <>);
            end if;
            if Page.Clip /= 0 then
               Lookup_Cue (State, 1, Page.Clip, Found, Cue);
               if not Found then return (others => <>); end if;
            end if;
         end;
      end loop;
      return Info;
   end Read_Prologue;

   function Result_Clip (State : Pak_State; Level, Alcohol : U32;
                         Strong, Tenth_Round : Boolean) return U32 is
      Start, Size, Count : U64;
      P0, P1 : U32;
      Found : Boolean;
      Strength : constant Interfaces.Unsigned_8 := (if Strong then 1 else 0);
      Tenth : constant Interfaces.Unsigned_8 := (if Tenth_Round then 2 else 1);
   begin
      if Level not in 1 .. 5 then return 0; end if;
      Lookup_Asset (State, 19, 0, Found, Start, Size, P0, P1);
      if not Found or else P0 /= 0 or else P1 /= 0 or else Size < 8
        or else Read_32 (State.Base, Start) /= 16#3153_5252#
      then
         return 0;
      end if;
      Count := U64 (Read_32 (State.Base, Start + 4));
      if Count not in 1 .. 64 or else Size /= 8 + Count * 12 then return 0; end if;
      for I in U64 range 0 .. Count - 1 loop
         declare
            Pos : constant U64 := Start + 8 + I * 12;
            Min : constant U32 := U32 (Byte_At (State.Base, Pos + 4)) +
              256 * U32 (Byte_At (State.Base, Pos + 5));
            Max : constant U32 := U32 (Byte_At (State.Base, Pos + 6)) +
              256 * U32 (Byte_At (State.Base, Pos + 7));
         begin
            if Byte_At (State.Base, Pos) = Strength
              and then U32 (Byte_At (State.Base, Pos + 1)) = Level
              and then Byte_At (State.Base, Pos + 2) in 0 | Tenth
              and then Byte_At (State.Base, Pos + 3) = 0
              and then Alcohol in Min .. Max
            then
               declare
                  Clip : constant U32 := Read_32 (State.Base, Pos + 8);
                  Cue : Video_Cue;
               begin
                  if Clip in 261 .. 324 then
                     Lookup_Cue (State, 0, Clip, Found, Cue);
                     if Found and then (Cue.Flags and 1) /= 0 then return Clip; end if;
                  end if;
                  return 0;
               end;
            end if;
         end;
      end loop;
      return 0;
   end Result_Clip;

   procedure Read_Fam_Header (State : Pak_State; Start, Count : out U64) is
      Size : U64;
      P0, P1 : U32;
      Found : Boolean;
   begin
      Count := 0;
      Lookup_Asset (State, 67, 0, Found, Start, Size, P0, P1);
      if not Found or else P0 /= 0 or else P1 /= 0 or else Size < 40
        or else Read_32 (State.Base, Start) /= 16#3143_4146#
        or else Read_32 (State.Base, Start + 36) /= 0
      then
         return;
      end if;
      Count := U64 (Read_32 (State.Base, Start + 4));
      if Count not in 1 .. 128 or else Size /= 40 + Count * 12 then
         Count := 0;
      end if;
   end Read_Fam_Header;

   function Select_Fam_Clip
     (State : Pak_State; Kind : Fam_Anim_Kind;
      Level, Alcohol : U32; Tenth_Round : Boolean) return Fam_Clip_Ref
   is
      Start, Count : U64;
      Table_Kind : constant Interfaces.Unsigned_8 :=
        Interfaces.Unsigned_8 (Fam_Anim_Kind'Pos (Kind) + 1);
      Clamped : constant U32 := U32'Max (1, U32'Min (5, Level));
      Tenth : constant Interfaces.Unsigned_8 := (if Tenth_Round then 2 else 1);
      Found : Boolean;
      Cue : Video_Cue;
   begin
      Read_Fam_Header (State, Start, Count);
      for I in U64 range 1 .. Count loop
         declare
            Pos : constant U64 := Start + 40 + (I - 1) * 12;
            Reel : constant Interfaces.Unsigned_8 := Byte_At (State.Base, Pos + 3);
         begin
            if Byte_At (State.Base, Pos) = Table_Kind
              and then U32 (Byte_At (State.Base, Pos + 1)) = Clamped
              and then Byte_At (State.Base, Pos + 2) in 0 | Tenth
              and then Reel in 0 | 7
              and then Alcohol in Read_16 (State.Base, Pos + 4) ..
                                  Read_16 (State.Base, Pos + 6)
            then
               Lookup_Cue (State, U32 (Reel), Read_32 (State.Base, Pos + 8), Found, Cue);
               if Found and then (Kind /= Fam_Idle or else (Cue.Flags and 1) /= 0) then
                  return (Reel => Reel, Clip => Cue.Clip_Id);
               end if;
               return (others => <>);
            end if;
         end;
      end loop;
      return (others => <>);
   end Select_Fam_Clip;

   function Read_Fam_Specials (State : Pak_State) return Fam_Special_Clips is
      Start, Count : U64;

      function Read_Special (Offset : U64) return Fam_Clip_Ref is
         Pos : constant U64 := Start + Offset;
         Reel : constant Interfaces.Unsigned_8 := Byte_At (State.Base, Pos);
         Loop_Flag : constant U32 := U32 (Byte_At (State.Base, Pos + 1));
         Clip : constant U32 := Read_16 (State.Base, Pos + 2);
         Found : Boolean;
         Cue : Video_Cue;
      begin
         Lookup_Cue (State, U32 (Reel), Clip, Found, Cue);
         if Found and then Loop_Flag <= 1 and then (Cue.Flags and 1) = Loop_Flag then
            return (Reel => Reel, Clip => Clip);
         end if;
         return (others => <>);
      end Read_Special;
   begin
      Read_Fam_Header (State, Start, Count);
      if Count = 0 then
         return (others => <>);
      end if;
      return (Final_Cheers => Read_Special (8), Final_Drink => Read_Special (12),
              Final_Result => Read_Special (16), Win_A => Read_Special (20),
              Win_B => Read_Special (24), Overkill_Low => Read_Special (28),
              Overkill_High => Read_Special (32));
   end Read_Fam_Specials;

   function Read_Victory (State : Pak_State; Chapter, Alcohol : U32; Tenth_Round : Boolean)
                          return Victory_Cues is
      Start, Size, Count : U64;
      P0, P1 : U32;
      Found : Boolean;
      Result : Victory_Cues;
      Tenth : constant Natural := (if Tenth_Round then 2 else 1);
      Header_Size : constant := 12;
      Row_Size : constant := 12;
      function Byte (Offset : U64) return Natural is (Natural (Byte_At (State.Base, Start + Offset)));
      function Short (Offset : U64) return U32 is (U32 (Byte (Offset) + 256 * Byte (Offset + 1)));
   begin
      if Chapter not in 1 .. 5 then return (others => <>); end if;
      Lookup_Asset (State, 30, 0, Found, Start, Size, P0, P1);
      if not Found or else P0 /= 0 or else P1 /= 0 or else Size < Header_Size
        or else Read_32 (State.Base, Start) /= 16#3143_4956#
        or else Read_32 (State.Base, Start + 4) /= 1
      then
         return (others => <>);
      end if;
      Count := U64 (Read_32 (State.Base, Start + 8));
      if Count not in 1 .. 32 or else Size /= Header_Size + Count * Row_Size then
         return (others => <>);
      end if;
      Lookup_Cue (State, Victory_Reel, 1, Found, Result.Standby);
      if not Found or else Result.Standby.Flags /= 1 then return (others => <>); end if;

      for I in U64 range 0 .. Count - 1 loop
         declare
            Pos : constant U64 := Header_Size + I * Row_Size;
            Clip : constant U32 := Read_32 (State.Base, Start + Pos + 8);
         begin
            if U32 (Byte (Pos)) = Chapter and then Byte (Pos + 1) in 0 | Tenth
              and then Short (Pos + 2) = 0 and then Alcohol in Short (Pos + 4) .. Short (Pos + 6)
            then
               Lookup_Cue (State, Victory_Reel, Clip, Found, Result.Reaction);
               if Found and then Result.Reaction.Flags = 0 then return Result; end if;
               return (others => <>);
            end if;
         end;
      end loop;
      return (others => <>);
   end Read_Victory;

   function Read_First_Win_Page (State : Pak_State; Info : First_Win_Info; Row : Interfaces.Unsigned_8)
                                 return First_Win_Page is
   begin
      if Row = 0 or else Row > Info.Total then return (others => <>); end if;
      declare
         Pos : constant U64 := Info.Offset + 8 + 8 * U64 (Row - 1);
      begin
         return (Clip => Read_32 (State.Base, Pos), Line => Byte_At (State.Base, Pos + 4),
                 Automatic => Byte_At (State.Base, Pos + 5) = 1,
                 Ticks => U32 (Byte_At (State.Base, Pos + 6)) + 256 * U32 (Byte_At (State.Base, Pos + 7)));
      end;
   end Read_First_Win_Page;

   function Read_First_Win (State : Pak_State) return First_Win_Info is
      Start, Size : U64;
      P0, P1 : U32;
      Found : Boolean;
      Info : First_Win_Info;
      Audio : Interfaces.Unsigned_8;
      Next_Line : Interfaces.Unsigned_8 := 1;
      Version : U32;
      Pages_End : U64;
   begin
      Lookup_Asset (State, 31, 0, Found, Start, Size, P0, P1);
      if not Found or else P0 /= 0 or else P1 /= 0 or else Size < 8 then
         return (others => <>);
      end if;
      Version := Read_32 (State.Base, Start);
      if Version not in 16#3153_5646# | 16#3253_5646# then
         return (others => <>);
      end if;
      Info.Offset := Start;
      Info.Total := Byte_At (State.Base, Start + 4);
      Info.Duel_End := Byte_At (State.Base, Start + 5);
      Audio := Byte_At (State.Base, Start + 6);
      Pages_End := 8 + 8 * U64 (Info.Total);
      if Info.Total not in 2 .. 16 or else Info.Duel_End /= Info.Total - 1
        or else Audio > 3 or else Byte_At (State.Base, Start + 7) /= 0
        or else Size /= Pages_End + (if Version = 16#3253_5646# then 3 else 0)
      then
         return (others => <>);
      end if;
      if Version = 16#3253_5646# then
         Info.Summary_Wait := U32 (Byte_At (State.Base, Start + Pages_End));
         Info.Search_Wait := U32 (Byte_At (State.Base, Start + Pages_End + 1));
         Info.Search_Fade := U32 (Byte_At (State.Base, Start + Pages_End + 2));
         if Info.Summary_Wait > 180 or else Info.Search_Wait > 180 or else Info.Search_Fade > 240 then
            return (others => <>);
         end if;
      end if;
      Info.Music := (Audio and 1) /= 0;
      Info.Sting := (Audio and 2) /= 0;
      for Row in 1 .. Info.Total loop
         declare
            Page : constant First_Win_Page := Read_First_Win_Page (State, Info, Row);
            Cue : Video_Cue;
         begin
            if (Page.Automatic and then Page.Ticks = 0)
              or else (Page.Line = 0 and then not Page.Automatic)
              or else (Page.Line /= 0 and then Page.Line /= Next_Line)
            then
               return (others => <>);
            end if;
            if Page.Line /= 0 then Next_Line := Next_Line + 1; end if;
            if Row <= Info.Duel_End then
               Lookup_Cue (State, Victory_Reel, Page.Clip, Found, Cue);
               if not Found then return (others => <>); end if;
            elsif Page.Clip /= 0 or else not Page.Automatic then
               return (others => <>);
            end if;
         end;
      end loop;
      if Next_Line /= 9 then return (others => <>); end if;
      return Info;
   end Read_First_Win;

   function Find_Reaction_Voice (State : Pak_State; Clip, Level : U32;
                                 Length, Entropy : U64) return Reaction_Voice is
      Found : Boolean;
      Offset, Size, Entry_Pos : U64;
      Rate, Channels, Timing, Routing : U32;
      Track : Interfaces.Unsigned_8;
      Count : Natural := 0;
      Options : array (1 .. 128) of Reaction_Voice;
   begin
      Lookup_Asset (State, 7, 0, Found, Offset, Size, Rate, Channels);
      if not Found or else Size < 8 or else Read_32 (State.Base, Offset) /= 16#3143_5652#
        or else Size /= 8 + U64 (Read_32 (State.Base, Offset + 4)) * 8
      then
         return (others => <>);
      end if;
      for I in U64 range 1 .. (Size - 8) / 8 loop
         Entry_Pos := Offset + I * 8;
         Timing := Read_32 (State.Base, Entry_Pos);
         Routing := Read_32 (State.Base, Entry_Pos + 4);
         Track := Interfaces.Unsigned_8 (Interfaces.Shift_Right (Routing, 16) and 255);
         if (Timing and 65535) = Clip and then Track in 1 .. 128
           and then U64 (Interfaces.Shift_Right (Timing, 16)) < Length and then
           Level in (Routing and 255) .. (Interfaces.Shift_Right (Routing, 8) and 255)
         then
            declare
               Voice_Offset, Voice_Size : U64;
            begin
               Lookup_Asset (State, 4, 16#3_0000# + U32 (Track), Found, Voice_Offset, Voice_Size, Rate, Channels);
               if Found and then Voice_Size >= 4 and then Rate = 48_000 and then Channels = 2 then
                  Count := Count + 1;
                  Options (Count) := (Track => Track, Tick => U64 (Interfaces.Shift_Right (Timing, 16)));
                  if Count = Options'Length then exit; end if;
               end if;
            end;
         end if;
      end loop;
      return (if Count = 0 then (others => <>) else Options (1 + Natural (Entropy mod U64 (Count))));
   end Find_Reaction_Voice;

   procedure Resolve_Cue_By_PTS (State : Pak_State; Reel_Id : U32; Start_PTS : U64;
                                 Found : out Boolean; Byte_Addr : out System.Address;
                                 Byte_Len : out U64) is
   begin
      Found := False; Byte_Addr := System.Null_Address; Byte_Len := 0;
      if State.Mounted then
         for I in 1 .. State.Cue_Count loop
            if State.Cues (I).Reel_Id = Reel_Id and then State.Cues (I).Start_PTS = Start_PTS then
               for J in 1 .. State.Entry_Count loop
                  if State.Entries (J).Kind = 1 and then State.Entries (J).Id = Reel_Id
                    and then State.Cues (I).End_Byte_Offset <= State.Entries (J).Size
                  then
                     Byte_Addr := Addr (State.Base, State.Entries (J).Offset + State.Cues (I).Sps_Pps_Offset);
                     Byte_Len := State.Cues (I).End_Byte_Offset - State.Cues (I).Sps_Pps_Offset;
                     Found := True;
                     return;
                  end if;
               end loop;
            end if;
         end loop;
      end if;
   end Resolve_Cue_By_PTS;
end OpenReflux.Pak;
