{ MIMICAPI.PAS -- Pascal binding to the MIMIC C core (core/mimic.h).

  The Pascal side owns supervision: menus, profiles, backups, curricula,
  the experiment catalog and the session journal. Everything that touches
  neurons, memories or learning runs in C, behind these routines.
  Strings cross the boundary as PChar; text results come back in a
  buffer the Pascal side owns (see Call* helpers below). }
unit MimicAPI;

{$mode objfpc}{$H+}
{ Unix: the core is linked in statically (bin/libmimic.a).
  Windows: the core is the DLL mimic.dll beside the program. }
{$IFDEF WINDOWS}
  {$DEFINE MIMICDLL}
{$ELSE}
  {$linklib mimic}
  {$linklib c}
  {$linklib m}
{$ENDIF}

interface

type
  PMimic = Pointer;

function mimic_create(identity: PChar): PMimic; cdecl; external {$IFDEF MIMICDLL}'mimic.dll'{$ENDIF} name 'mimic_create';
procedure mimic_destroy(m: PMimic); cdecl; external {$IFDEF MIMICDLL}'mimic.dll'{$ENDIF} name 'mimic_destroy';
function mimic_save(m: PMimic; path: PChar): LongInt; cdecl; external {$IFDEF MIMICDLL}'mimic.dll'{$ENDIF} name 'mimic_save';
function mimic_load(path: PChar): PMimic; cdecl; external {$IFDEF MIMICDLL}'mimic.dll'{$ENDIF} name 'mimic_load';
function mimic_version: PChar; cdecl; external {$IFDEF MIMICDLL}'mimic.dll'{$ENDIF} name 'mimic_version';
function mimic_set_role(m: PMimic; role: PChar): LongInt; cdecl; external {$IFDEF MIMICDLL}'mimic.dll'{$ENDIF} name 'mimic_set_role';
function mimic_set_identity(m: PMimic; name: PChar): LongInt; cdecl; external {$IFDEF MIMICDLL}'mimic.dll'{$ENDIF} name 'mimic_set_identity';
function mimic_set_consent(m: PMimic; st: PChar): LongInt; cdecl; external {$IFDEF MIMICDLL}'mimic.dll'{$ENDIF} name 'mimic_set_consent';
function mimic_observe_text(m: PMimic; text, speaker: PChar): LongInt; cdecl; external {$IFDEF MIMICDLL}'mimic.dll'{$ENDIF} name 'mimic_observe_text';
function mimic_observe_pair(m: PMimic; stim, resp, src: PChar): LongInt; cdecl; external {$IFDEF MIMICDLL}'mimic.dll'{$ENDIF} name 'mimic_observe_pair';
function mimic_observe_record(m: PMimic; rec: PChar): LongInt; cdecl; external {$IFDEF MIMICDLL}'mimic.dll'{$ENDIF} name 'mimic_observe_record';
function mimic_train_file(m: PMimic; path: PChar; out_: PChar; len: LongInt): LongInt; cdecl; external {$IFDEF MIMICDLL}'mimic.dll'{$ENDIF} name 'mimic_train_file';
function mimic_respond(m: PMimic; input: PChar; out_: PChar; len: LongInt): LongInt; cdecl; external {$IFDEF MIMICDLL}'mimic.dll'{$ENDIF} name 'mimic_respond';
function mimic_feedback(m: PMimic; score: Double): LongInt; cdecl; external {$IFDEF MIMICDLL}'mimic.dll'{$ENDIF} name 'mimic_feedback';
function mimic_correct(m: PMimic; better: PChar; out_: PChar; len: LongInt): LongInt; cdecl; external {$IFDEF MIMICDLL}'mimic.dll'{$ENDIF} name 'mimic_correct';
function mimic_generate(m: PMimic; topic: PChar; sentences: LongInt; out_: PChar; len: LongInt): LongInt; cdecl; external {$IFDEF MIMICDLL}'mimic.dll'{$ENDIF} name 'mimic_generate';
function mimic_sleep(m: PMimic; out_: PChar; len: LongInt): LongInt; cdecl; external {$IFDEF MIMICDLL}'mimic.dll'{$ENDIF} name 'mimic_sleep';
function mimic_self_tune(m: PMimic; out_: PChar; len: LongInt): LongInt; cdecl; external {$IFDEF MIMICDLL}'mimic.dll'{$ENDIF} name 'mimic_self_tune';
function mimic_experiment(m: PMimic; kind: PChar; trials: LongInt; logpath: PChar; out_: PChar; len: LongInt): LongInt; cdecl; external {$IFDEF MIMICDLL}'mimic.dll'{$ENDIF} name 'mimic_experiment';
function mimic_evaluate_file(m: PMimic; path: PChar; out_: PChar; len: LongInt): LongInt; cdecl; external {$IFDEF MIMICDLL}'mimic.dll'{$ENDIF} name 'mimic_evaluate_file';
function mimic_report(m: PMimic; what: PChar; out_: PChar; len: LongInt): LongInt; cdecl; external {$IFDEF MIMICDLL}'mimic.dll'{$ENDIF} name 'mimic_report';
function mimic_command(m: PMimic; line: PChar; out_: PChar; len: LongInt): LongInt; cdecl; external {$IFDEF MIMICDLL}'mimic.dll'{$ENDIF} name 'mimic_command';
function mimic_status_line(m: PMimic; out_: PChar; len: LongInt): LongInt; cdecl; external {$IFDEF MIMICDLL}'mimic.dll'{$ENDIF} name 'mimic_status_line';
function mimic_stat(m: PMimic; name: PChar): Double; cdecl; external {$IFDEF MIMICDLL}'mimic.dll'{$ENDIF} name 'mimic_stat';

{ convenience wrappers: return the C text result as a Pascal string }
function Report(m: PMimic; const What: string): string;
function Respond(m: PMimic; const Input: string): string;
function Command(m: PMimic; const Line: string): string;
function TrainFile(m: PMimic; const Path: string): string;
function Evaluate(m: PMimic; const Path: string): string;
function Generate(m: PMimic; const Topic: string; Sentences: Integer): string;
function Correct(m: PMimic; const Better: string): string;
function Sleep_(m: PMimic): string;
function SelfTune(m: PMimic): string;
function Experiment(m: PMimic; const Kind: string; Trials: Integer; const Log: string): string;
function StatusLine(m: PMimic): string;
function Stat(m: PMimic; const Name: string): Double;

implementation

const
  BUFSIZE = 262144;
var
  Buf: array[0..BUFSIZE - 1] of Char;

function Take: string;
begin
  Result := string(PChar(@Buf[0]));   { AnsiString copy: no 255-char limit }
end;

function Report(m: PMimic; const What: string): string;
begin Buf[0] := #0; mimic_report(m, PChar(What), @Buf[0], BUFSIZE); Result := Take; end;

function Respond(m: PMimic; const Input: string): string;
begin Buf[0] := #0; mimic_respond(m, PChar(Input), @Buf[0], BUFSIZE); Result := Take; end;

function Command(m: PMimic; const Line: string): string;
begin Buf[0] := #0; mimic_command(m, PChar(Line), @Buf[0], BUFSIZE); Result := Take; end;

function TrainFile(m: PMimic; const Path: string): string;
begin Buf[0] := #0; mimic_train_file(m, PChar(Path), @Buf[0], BUFSIZE); Result := Take; end;

function Evaluate(m: PMimic; const Path: string): string;
begin Buf[0] := #0; mimic_evaluate_file(m, PChar(Path), @Buf[0], BUFSIZE); Result := Take; end;

function Generate(m: PMimic; const Topic: string; Sentences: Integer): string;
begin Buf[0] := #0; mimic_generate(m, PChar(Topic), Sentences, @Buf[0], BUFSIZE); Result := Take; end;

function Correct(m: PMimic; const Better: string): string;
begin Buf[0] := #0; mimic_correct(m, PChar(Better), @Buf[0], BUFSIZE); Result := Take; end;

function Sleep_(m: PMimic): string;
begin Buf[0] := #0; mimic_sleep(m, @Buf[0], BUFSIZE); Result := Take; end;

function SelfTune(m: PMimic): string;
begin Buf[0] := #0; mimic_self_tune(m, @Buf[0], BUFSIZE); Result := Take; end;

function Experiment(m: PMimic; const Kind: string; Trials: Integer; const Log: string): string;
begin Buf[0] := #0; mimic_experiment(m, PChar(Kind), Trials, PChar(Log), @Buf[0], BUFSIZE); Result := Take; end;

function StatusLine(m: PMimic): string;
begin Buf[0] := #0; mimic_status_line(m, @Buf[0], BUFSIZE); Result := Take; end;

function Stat(m: PMimic; const Name: string): Double;
begin Result := mimic_stat(m, PChar(Name)); end;

end.
