with Interfaces;
with System;
with OpenReflux.Match;
with OpenReflux.RNG;

package OpenReflux.PvP is
   use Interfaces;
   subtype Seat_Id_Type is Unsigned_8 range 1 .. 4;
   subtype PIN_Type is Natural range 0 .. 9_999;
   type PvP_Mode is (One_V_One, Party_Roulette);
   type PvP_Command is record
      Msg_Type : Unsigned_8 := 0;
      Arg_Primary : Unsigned_8 := 0;
      Arg_Secondary : Unsigned_8 := 0;
      Session_Token : Unsigned_32 := 0;
   end record;
   type Crowd_Vote_Array is array (1 .. 3) of Unsigned_8;
   type PvP_State is record
      PIN : PIN_Type := 0;
      Salt : Unsigned_32 := 0;
      Mode : PvP_Mode := One_V_One;
      Party_Count : Seat_Id_Type := 1;
      Current_Seat : Seat_Id_Type := 1;
      Connected_Mask : Unsigned_8 := 0;
      Bluff_Tokens : Natural range 0 .. 1 := 1;
      Active_Bluff_Emote : Bluff_Emote := Bluff_None;
      Clock_Ms : Natural range 0 .. 15_000 := 15_000;
      Observed_Turn : Positive := 1;
      Clock_Active : Boolean := False;
      Clock_Draft : Boolean := False;
      Crowd_Votes : Crowd_Vote_Array := [others => 0];
      Crowd_Voted_Mask : Unsigned_8 := 0;
      Crowd_Vote_Active : Boolean := False;
   end record;
   function Majority_Vote (State : PvP_State) return Natural;
   function Compute_Expected_Token
     (PIN : PIN_Type; Seat : Seat_Id_Type; Salt : Unsigned_32 := 0) return Unsigned_32;
   function Get_Seat_Token (State : PvP_State; Seat : Seat_Id_Type) return Unsigned_32;
   procedure Start_Party_Match
     (State : out PvP_State; Match : out OpenReflux.Match.Match_State;
      Config : OpenReflux.Match.Match_Config; RNG : in out OpenReflux.RNG.RNG_State;
      PIN : PIN_Type; Salt : Unsigned_32; Party_Count : Seat_Id_Type);
   procedure Apply_Cmd
     (State : in out PvP_State; Match : in out OpenReflux.Match.Match_State;
      RNG : in out OpenReflux.RNG.RNG_State; Seat_Id : Unsigned_8;
      Cmd : PvP_Command; Accepted : out Boolean);
   procedure Tick_PvP_Clock
     (PvP : in out PvP_State; Match : in out OpenReflux.Match.Match_State;
      RNG : in out OpenReflux.RNG.RNG_State; DT_Ms : Natural);
   -- Out_Len is zero on failure; no terminator is included or required.
   procedure Build_PvP_JSON
     (State : PvP_State; Match : OpenReflux.Match.Match_State;
      Seat_Id : Unsigned_8; Buf_Addr : System.Address; Buf_Cap : Natural;
      Out_Len : out Natural; Status_OK : out Boolean);
end OpenReflux.PvP;
