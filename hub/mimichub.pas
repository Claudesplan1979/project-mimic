{ MIMICHUB.PAS -- PROJECT MIMIC CONTROL HUB

  The supervisor console. One screen shows the state of the current mind;
  every subsystem is one key away. Responsibilities of this Pascal layer
  (spec section 10):
    - experimental control ......... experiments lab, trial logs, CATALOG.TXT
    - learning procedures .......... training files, curricula, evaluation
    - behavioural organisation ..... roles, identity, consent, teaching
    - data cataloguing ............. profiles, versioned backups, journal
    - system supervision ........... safety report, rollback, self-tune gate
    - diagnostic interfaces ........ memory inspector, neural diagnostics
  All neural computation happens in the C core (unit MimicAPI).

  Usage:  mimichub [profile]      (run from the project directory, or set
                                   MIMIC_HOME to it)                       }
program MimicHub;

{$mode objfpc}{$H+}

uses
  {$IFDEF UNIX} termio, {$ENDIF}
  {$IFDEF WINDOWS} Windows, {$ENDIF}
  SysUtils, Classes, StrUtils, MimicAPI;

const
  HUBVER = 'CONTROL HUB 2.0';
  ROLES: array[0..5] of string = ('storyteller', 'teacher', 'helper', 'organizer', 'persona', 'custom');
  STARTER: array[0..5] of string = ('storyteller.txt', 'teacher_science.txt', 'helper.txt',
                                    'organizer_records.txt', 'persona_example.txt', '');
  KEEP_BACKUPS = 10;

var
  Home, ProfileDir, BackupDir, ExpDir, TrainDir: string;
  Mind: PMimic = nil;
  Profile: string = '';
  Dirty: Boolean = False;
  Fancy: Boolean;
  Running: Boolean = True;

{ ------------------------------------------------------------------ }
{  small utilities                                                    }
{ ------------------------------------------------------------------ }

function Ask(const Prompt: string): string;
begin
  Write(Prompt);
  if EOF(Input) then begin Result := 'Q'; Running := False; Exit; end;
  ReadLn(Result);
  Result := Trim(Result);
end;

procedure Pause;
begin
  if Fancy then Ask('  -- press RETURN --');
end;

procedure Cls;
begin
  if Fancy then Write(#27'[2J'#27'[H') else WriteLn;
end;

function Pad(const S: string; N: Integer): string;
begin
  Result := Copy(S, 1, N);
  while Length(Result) < N do Result := Result + ' ';
end;

function Rule(C: Char): string;
begin
  Result := '+' + StringOfChar(C, 78) + '+';
end;

function Row(const S: string): string;
begin
  Result := '| ' + Pad(S, 76) + ' |';
end;

function Stamp: string;
begin
  Result := FormatDateTime('yyyy-mm-dd hh:nn:ss', Now);
end;

function ProfilePath(const Name: string): string;
begin
  Result := ProfileDir + Name + '.mim';
end;

procedure Journal(const Msg: string);
var F: TextFile; P: string;
begin
  if Profile = '' then Exit;
  P := ProfileDir + Profile + '.journal';
  AssignFile(F, P);
  if FileExists(P) then Append(F) else Rewrite(F);
  WriteLn(F, Stamp, '  ', Msg);
  CloseFile(F);
end;

function CopyFileTo(const Src, Dst: string): Boolean;
var A, B: TFileStream;
begin
  Result := False;
  if not FileExists(Src) then Exit;
  A := TFileStream.Create(Src, fmOpenRead);
  try
    B := TFileStream.Create(Dst, fmCreate);
    try B.CopyFrom(A, 0); Result := True; finally B.Free; end;
  finally A.Free; end;
end;

function ResolvePath(const P: string): string;
begin
  if P = '' then Exit('');
  if FileExists(P) then Exit(P);
  if FileExists(Home + P) then Exit(Home + P);
  if FileExists(TrainDir + P) then Exit(TrainDir + P);
  Result := P;
end;

{ ------------------------------------------------------------------ }
{  profiles and versioned backups                                     }
{ ------------------------------------------------------------------ }

function NextBackupNo(const Name: string): Integer;
var SR: TSearchRec; N, Best: Integer; S: string;
begin
  Best := 0;
  if FindFirst(BackupDir + Name + '.*.mim', faAnyFile, SR) = 0 then
  begin
    repeat
      S := SR.Name;
      Delete(S, 1, Length(Name) + 1);
      S := Copy(S, 1, Pos('.', S) - 1);
      N := StrToIntDef(S, 0);
      if N > Best then Best := N;
    until FindNext(SR) <> 0;
    FindClose(SR);
  end;
  Result := Best + 1;
end;

procedure PruneBackups(const Name: string);
var L: TStringList; SR: TSearchRec; I: Integer;
begin
  L := TStringList.Create;
  try
    if FindFirst(BackupDir + Name + '.*.mim', faAnyFile, SR) = 0 then
    begin
      repeat L.Add(SR.Name); until FindNext(SR) <> 0;
      FindClose(SR);
    end;
    L.Sort;
    for I := 0 to L.Count - KEEP_BACKUPS - 1 do DeleteFile(BackupDir + L[I]);
  finally L.Free; end;
end;

procedure SaveMind(const Why: string);
var Ver: string;
begin
  if (Mind = nil) or (Profile = '') then Exit;
  if FileExists(ProfilePath(Profile)) then
  begin
    Ver := Format('%s%s.%.4d.mim', [BackupDir, Profile, NextBackupNo(Profile)]);
    CopyFileTo(ProfilePath(Profile), Ver);
    PruneBackups(Profile);
  end;
  if mimic_save(Mind, PChar(ProfilePath(Profile))) = 0 then
  begin
    Dirty := False;
    Journal('SAVE (' + Why + ')');
    WriteLn('  saved ', ProfilePath(Profile));
  end
  else WriteLn('  ** SAVE FAILED: ', ProfilePath(Profile));
end;

procedure CloseMind;
begin
  if Mind <> nil then
  begin
    if Dirty then
      if UpperCase(Ask('  Unsaved learning. Save first? (Y/N) ')) <> 'N' then SaveMind('on close');
    mimic_destroy(Mind);
    Mind := nil;
  end;
end;

function OpenProfile(const Name: string): Boolean;
var M: PMimic;
begin
  Result := False;
  M := mimic_load(PChar(ProfilePath(Name)));
  if M = nil then begin WriteLn('  cannot load profile "', Name, '"'); Exit; end;
  CloseMind;
  Mind := M; Profile := Name; Dirty := False;
  Journal('OPEN');
  Result := True;
end;

procedure ListProfiles(L: TStrings);
var SR: TSearchRec;
begin
  L.Clear;
  if FindFirst(ProfileDir + '*.mim', faAnyFile, SR) = 0 then
  begin
    repeat L.Add(ChangeFileExt(SR.Name, '')); until FindNext(SR) <> 0;
    FindClose(SR);
  end;
  TStringList(L).Sort;
end;

procedure NewProfile;
var Name, Ident, R, Pack: string; I, RI: Integer;
begin
  WriteLn;
  WriteLn('  NEW PROFILE: a new, untrained mind that will learn to be one kind of program.');
  Name := Ask('  profile name (letters/digits): ');
  if Name = '' then Exit;
  if FileExists(ProfilePath(Name)) then begin WriteLn('  profile exists'); Pause; Exit; end;
  for I := 0 to High(ROLES) do WriteLn('    ', I + 1, ') ', ROLES[I]);
  RI := StrToIntDef(Ask('  role [1-6]: '), 3) - 1;
  if (RI < 0) or (RI > High(ROLES)) then RI := 2;
  Ident := Ask('  identity (name it answers to) [MIMIC]: ');
  if Ident = '' then Ident := 'MIMIC';
  CloseMind;
  Mind := mimic_create(PChar(Ident));
  mimic_set_role(Mind, PChar(ROLES[RI]));
  Profile := Name; Dirty := True;
  Journal('CREATE role=' + ROLES[RI] + ' identity=' + Ident);
  if STARTER[RI] <> '' then
  begin
    Pack := TrainDir + STARTER[RI];
    R := Ask('  train on starter pack ' + STARTER[RI] + '? (Y/N) ');
    if UpperCase(R) <> 'N' then
    begin
      Write(TrainFile(Mind, Pack));
      Journal('TRAIN ' + Pack);
    end;
  end;
  SaveMind('created');
  Pause;
end;

procedure ProfilesMenu;
var L: TStringList; I: Integer; C: string;
begin
  L := TStringList.Create;
  try
    repeat
      Cls;
      WriteLn(Rule('=')); WriteLn(Row('PROFILES  (each profile is one trained mind; files in profiles/)')); WriteLn(Rule('='));
      ListProfiles(L);
      if L.Count = 0 then WriteLn('  (none yet)');
      for I := 0 to L.Count - 1 do
        WriteLn('  ', I + 1:3, ') ', Pad(L[I], 24), IfThen(L[I] = Profile, ' <- open', ''));
      WriteLn;
      C := UpperCase(Ask('  number = open, N = new, D = delete, RETURN = back: '));
      if C = 'N' then NewProfile
      else if C = 'D' then
      begin
        I := StrToIntDef(Ask('  delete which number? '), 0) - 1;
        if (I >= 0) and (I < L.Count) and (L[I] <> Profile) then
          if Ask('  type the name to confirm: ') = L[I] then
          begin
            CopyFileTo(ProfilePath(L[I]), BackupDir + L[I] + '.deleted.mim');
            DeleteFile(ProfilePath(L[I]));
            WriteLn('  deleted (a copy was kept in backups/)'); Pause;
          end;
      end
      else if StrToIntDef(C, 0) > 0 then
      begin
        I := StrToIntDef(C, 0) - 1;
        if (I < L.Count) and OpenProfile(L[I]) then Exit;
        Pause;
      end;
    until (C = '') or not Running;
  finally L.Free; end;
end;

procedure BackupsMenu;
var L: TStringList; SR: TSearchRec; I: Integer; C: string; M: PMimic;
begin
  if Profile = '' then Exit;
  L := TStringList.Create;
  try
    if FindFirst(BackupDir + Profile + '.*.mim', faAnyFile, SR) = 0 then
    begin
      repeat L.Add(SR.Name); until FindNext(SR) <> 0;
      FindClose(SR);
    end;
    L.Sort;
    Cls;
    WriteLn(Rule('=')); WriteLn(Row('VERSIONED BACKUPS OF "' + Profile + '"  (one per save, newest last)')); WriteLn(Rule('='));
    for I := 0 to L.Count - 1 do
      WriteLn('  ', I + 1:3, ') ', Pad(L[I], 36), FormatDateTime('yyyy-mm-dd hh:nn', FileDateToDateTime(FileAge(BackupDir + L[I]))));
    if L.Count = 0 then WriteLn('  (no backups yet: one is made every time you save)');
    C := Ask('  number to ROLL BACK to (current state is backed up first), RETURN = back: ');
    I := StrToIntDef(C, 0) - 1;
    if (I >= 0) and (I < L.Count) then
    begin
      M := mimic_load(PChar(BackupDir + L[I]));
      if M = nil then WriteLn('  backup unreadable')
      else
      begin
        SaveMind('before rollback');
        mimic_destroy(Mind); Mind := M;
        Dirty := True;
        SaveMind('rolled back to ' + L[I]);
        Journal('ROLLBACK to ' + L[I]);
        WriteLn('  rolled back to ', L[I]);
      end;
      Pause;
    end;
  finally L.Free; end;
end;

{ ------------------------------------------------------------------ }
{  the dashboard                                                      }
{ ------------------------------------------------------------------ }

procedure Dashboard;
var S: string;
begin
  Cls;
  WriteLn(Rule('='));
  WriteLn(Row('PROJECT MIMIC  --  ' + HUBVER + Pad('', 18) + string(mimic_version)));
  WriteLn(Rule('='));
  if Mind = nil then
    WriteLn(Row('NO MIND LOADED.  Press P to open or create a profile.'))
  else
  begin
    WriteLn(Row(Format('PROFILE %s    IDENTITY %s    ROLE %s',
      [Profile, Report(Mind, 'identity'), UpperCase(Report(Mind, 'role'))])));
    if Stat(Mind, 'persona') > 0 then
      WriteLn(Row('** SIMULATED PERSONA: imitation learned from recorded examples **'));
    WriteLn(Row(Format('WORDS %.0f  SYNAPSES %.0f  BEHAVIOURS %.0f  FACTS %.0f  EPISODES %.0f  CATEGORIES %.0f',
      [Stat(Mind, 'vocab'), Stat(Mind, 'synapses'), Stat(Mind, 'assoc'), Stat(Mind, 'facts'),
       Stat(Mind, 'episodes'), Stat(Mind, 'clusters')])));
    S := Format('PREDICTION %.1f%%  NOVELTY %.2f  AGE %.0f  OBSERVED %.0f  EXPERIMENTS %.0f',
      [100 * Stat(Mind, 'predacc'), Stat(Mind, 'novelty'), Stat(Mind, 'ticks'), Stat(Mind, 'observations'),
       Stat(Mind, 'experiments')]);
    if Dirty then S := S + '  [UNSAVED]';
    WriteLn(Row(S));
  end;
  WriteLn(Rule('-'));
  WriteLn(Row(' 1 Converse            6 Neural diagnostics     P Profiles (open / new)'));
  WriteLn(Row(' 2 Train from file     7 Experiments lab        B Backups / rollback'));
  WriteLn(Row(' 3 Teach directly      8 Sleep (consolidate)    S Save'));
  WriteLn(Row(' 4 Role, identity,     9 Self-tune (guarded)    C Curriculum (train+test)'));
  WriteLn(Row('   consent, safety     E Evaluate on a test     J Journal'));
  WriteLn(Row(' 5 Memory inspector    G Generate (story/text)  Q Quit'));
  WriteLn(Rule('-'));
end;

{ ------------------------------------------------------------------ }
{  subsystems                                                         }
{ ------------------------------------------------------------------ }

procedure Converse;
var L, R: string;
begin
  WriteLn;
  WriteLn('  CONVERSATION with ', Report(Mind, 'identity'), '.  Commands:');
  WriteLn('    /good  /bad   reward or punish the last answer');
  WriteLn('    /fix <answer> teach the answer it should have given');
  WriteLn('    /why          show how the last answer was chosen');
  WriteLn('    /back         return to the hub');
  if Stat(Mind, 'persona') > 0 then
    WriteLn('  NOTE: this is a SIMULATED PERSONA built from recorded examples.');
  WriteLn;
  repeat
    L := Ask('  YOU> ');
    if not Running then Break;
    if L = '' then Continue;
    if (L = '/back') or (L = '/b') then Break;
    if L = '/good' then begin mimic_feedback(Mind, 1); WriteLn('        (reinforced)'); Journal('REWARD'); Dirty := True; Continue; end;
    if L = '/bad' then begin mimic_feedback(Mind, -1); WriteLn('        (punished -- /fix <answer> to teach the right one)'); Journal('PUNISH'); Dirty := True; Continue; end;
    if L = '/why' then begin WriteLn('        ', Report(Mind, 'last')); Continue; end;
    if Copy(L, 1, 5) = '/fix ' then
    begin
      WriteLn('        ', Correct(Mind, Copy(L, 6, MaxInt)));
      Journal('CORRECT ' + Copy(L, 6, 60)); Dirty := True; Continue;
    end;
    R := Respond(Mind, L);
    Dirty := True;
    WriteLn('  ', UpperCase(Copy(Report(Mind, 'identity'), 1, 12)), '> ', R);
  until False;
end;

procedure TrainMenu;
var P, R: string; SR: TSearchRec;
begin
  WriteLn;
  WriteLn('  Training files in ', TrainDir, ':');
  if FindFirst(TrainDir + '*.txt', faAnyFile, SR) = 0 then
  begin
    repeat WriteLn('    ', SR.Name); until FindNext(SR) <> 0;
    FindClose(SR);
  end;
  WriteLn('  (format: docs/TRAINING.md -- passages, Q:/A: pairs, Name: transcripts, @records)');
  P := ResolvePath(Ask('  file to observe: '));
  if P = '' then Exit;
  if not FileExists(P) then begin WriteLn('  no such file'); Pause; Exit; end;
  R := TrainFile(Mind, P);
  Write(R);
  Journal('TRAIN ' + P);
  Dirty := True;
  Pause;
end;

procedure TeachMenu;
var C, A, B: string;
begin
  WriteLn;
  WriteLn('  TEACH DIRECTLY');
  WriteLn('    1) a behaviour  (when you hear X, respond Y)');
  WriteLn('    2) a passage    (observe text: facts, phrasing, vocabulary)');
  WriteLn('    3) a record     (one data item for the organiser)');
  C := Ask('  choice: ');
  if C = '1' then
  begin
    A := Ask('  when you hear: '); if A = '' then Exit;
    B := Ask('  respond with : '); if B = '' then Exit;
    mimic_observe_pair(Mind, PChar(A), PChar(B), 'taught');
    Journal('TEACH PAIR ' + Copy(A, 1, 40));
  end
  else if C = '2' then
  begin
    A := Ask('  text: '); if A = '' then Exit;
    B := Ask('  who said/wrote it (blank = narrator): ');
    if B = '' then mimic_observe_text(Mind, PChar(A), nil)
    else mimic_observe_text(Mind, PChar(A), PChar(B));
    Journal('TEACH TEXT ' + Copy(A, 1, 40));
  end
  else if C = '3' then
  begin
    A := Ask('  record: '); if A = '' then Exit;
    mimic_observe_record(Mind, PChar(A));
    Journal('TEACH RECORD ' + Copy(A, 1, 40));
  end
  else Exit;
  Dirty := True;
  WriteLn('  learned.');
end;

procedure RoleMenu;
var C, A: string; I: Integer;
begin
  repeat
    WriteLn;
    WriteLn('  ROLE & IDENTITY   (role: ', Report(Mind, 'role'), ', identity: ', Report(Mind, 'identity'), ')');
    WriteLn('    1) change role       2) change identity    3) record consent');
    WriteLn('    4) curiosity on/off  5) safety report      6) reset strategy values');
    C := Ask('  choice (RETURN = back): ');
    if C = '1' then
    begin
      for I := 0 to High(ROLES) do Write('  ', I + 1, ')', ROLES[I]);
      WriteLn;
      I := StrToIntDef(Ask('  role: '), 0) - 1;
      if (I >= 0) and (I <= High(ROLES)) then
      begin
        if (ROLES[I] = 'persona') and (Stat(Mind, 'consent') <= 0) then
          WriteLn('  WARNING: no consent recorded. Persona transcripts will be refused until you record one (option 3).');
        mimic_set_role(Mind, PChar(ROLES[I])); Dirty := True; Journal('ROLE ' + ROLES[I]);
      end;
    end
    else if C = '2' then
    begin
      A := Ask('  new identity: ');
      if A <> '' then begin mimic_set_identity(Mind, PChar(A)); Dirty := True; Journal('IDENTITY ' + A); end;
    end
    else if C = '3' then
    begin
      WriteLn('  For a real person: who gave permission, when, and for what use.');
      A := Ask('  consent statement: ');
      if A <> '' then begin mimic_set_consent(Mind, PChar(A)); Dirty := True; Journal('CONSENT ' + A); end;
    end
    else if C = '4' then
    begin
      A := Ask('  curious (on/off): ');
      WriteLn('  ', Command(Mind, 'curious ' + A)); Dirty := True;
    end
    else if C = '5' then Write(Report(Mind, 'safety'))
    else if C = '6' then begin WriteLn('  ', Command(Mind, 'reset-strategy')); Dirty := True; end;
  until (C = '') or not Running;
end;

procedure MemoryMenu;
var C, A: string;
begin
  repeat
    WriteLn;
    WriteLn('  MEMORY INSPECTOR');
    WriteLn('    1) behaviours (associative)   2) facts (semantic)     3) categories');
    WriteLn('    4) episodes (latest)          5) search episodes      6) sensory buffer');
    WriteLn('    7) memory overview            8) forget an item');
    C := Ask('  choice (RETURN = back): ');
    if C = '1' then Write(Report(Mind, 'assoc'))
    else if C = '2' then Write(Report(Mind, 'facts'))
    else if C = '3' then Write(Report(Mind, 'clusters'))
    else if C = '4' then Write(Report(Mind, 'episodes'))
    else if C = '5' then begin A := Ask('  search for: '); if A <> '' then Write(Report(Mind, 'find ' + A)); end
    else if C = '6' then Write(Report(Mind, 'sense'))
    else if C = '7' then Write(Report(Mind, 'memory'))
    else if C = '8' then
    begin
      A := Ask('  forget what (assoc|fact|episode) and number, e.g. "fact 3": ');
      if A <> '' then begin WriteLn('  ', Command(Mind, 'forget ' + A)); Journal('FORGET ' + A); Dirty := True; end;
    end;
  until (C = '') or not Running;
end;

procedure NeuralMenu;
var C, A: string;
begin
  repeat
    WriteLn;
    WriteLn('  NEURAL DIAGNOSTICS  (virtual analog brain -- all values SIMULATED)');
    WriteLn('    1) statistics            2) short-term memory (active neurons)');
    WriteLn('    3) strongest synapses    4) inspect a concept neuron');
    WriteLn('    5) oscilloscope trace    6) parameters      7) set a parameter');
    C := Ask('  choice (RETURN = back): ');
    if C = '1' then Write(Report(Mind, 'stats'))
    else if C = '2' then Write(Report(Mind, 'neurons'))
    else if C = '3' then Write(Report(Mind, 'synapses'))
    else if C = '4' then begin A := Ask('  word: '); if A <> '' then Write(Report(Mind, 'word ' + A)); end
    else if C = '5' then begin A := Ask('  word to drive: '); if A <> '' then Write(Report(Mind, 'trace ' + A)); end
    else if C = '6' then Write(Report(Mind, 'params'))
    else if C = '7' then
    begin
      A := Ask('  <param> <value>: ');
      if A <> '' then begin WriteLn('  ', Command(Mind, 'set ' + A)); Journal('SET ' + A); Dirty := True; end;
    end;
  until (C = '') or not Running;
end;

procedure CatalogExperiment(const Kind: string; Trials: Integer; const Log, Res: string);
var F: TextFile; P, Line: string; I: Integer;
begin
  P := ExpDir + 'CATALOG.TXT';
  AssignFile(F, P);
  if FileExists(P) then Append(F)
  else
  begin
    Rewrite(F);
    WriteLn(F, '# PROJECT MIMIC EXPERIMENT CATALOG -- every entry is SIMULATION data (no hardware attached)');
    WriteLn(F, '# date time | profile | experiment | trials | log | result');
  end;
  Line := '';
  I := Pos('RESULT:', Res);
  if I > 0 then Line := Trim(Copy(Res, I + 7, Pos(#10, Copy(Res, I, MaxInt)) - 8));
  WriteLn(F, Stamp, ' | ', Profile, ' | ', Kind, ' | ', Trials, ' | ', ExtractFileName(Log), ' | ', Line);
  CloseFile(F);
end;

procedure ExperimentsMenu;
const KINDS: array[0..3] of string = ('habituation', 'conditioning', 'propagation', 'variability');
var C, Log, R: string; K, T, N: Integer; SR: TSearchRec;
begin
  repeat
    WriteLn;
    WriteLn('  EXPERIMENTS LAB  -- isolated 16-neuron bench network, same neuron equations as the brain.');
    WriteLn('  Learned memories are not touched. Every result is labelled SIMULATION.');
    WriteLn('    1) habituation    repeated stimulus: does the response fall? does a novel one not?');
    WriteLn('    2) conditioning   tone paired with food: does tone alone come to trigger the response?');
    WriteLn('    3) propagation    signal along an 8-neuron chain: reach and delay per stage');
    WriteLn('    4) variability    randomised wiring: spread of outcomes, reverberation');
    WriteLn('    5) battery        all four, logged and catalogued');
    WriteLn('    6) view catalog   7) experimental memory of this mind');
    C := Ask('  choice (RETURN = back): ');
    K := StrToIntDef(C, 0);
    if (K >= 1) and (K <= 5) then
    begin
      T := StrToIntDef(Ask('  trials [100]: '), 100);
      for N := 0 to 3 do
        if (K = 5) or (K = N + 1) then
        begin
          Log := Format('%s%s_%s_%s.csv', [ExpDir, Profile, KINDS[N], FormatDateTime('yyyymmdd_hhnnss', Now)]);
          R := Experiment(Mind, KINDS[N], T, Log);
          Write(R);
          CatalogExperiment(KINDS[N], T, Log, R);
          Journal('EXPERIMENT ' + KINDS[N] + ' x' + IntToStr(T));
          Dirty := True;
        end;
    end
    else if C = '6' then
    begin
      if FindFirst(ExpDir + 'CATALOG.TXT', faAnyFile, SR) = 0 then
      begin
        FindClose(SR);
        with TStringList.Create do
        try
          LoadFromFile(ExpDir + 'CATALOG.TXT');
          for N := 0 to Count - 1 do WriteLn('  ', Strings[N]);
        finally Free; end;
      end
      else WriteLn('  catalog empty');
    end
    else if C = '7' then Write(Report(Mind, 'experiments'));
  until (C = '') or not Running;
end;

procedure EvaluateMenu;
var P, R: string;
begin
  WriteLn('  A test file holds Q:/A: pairs (worded differently from training) and');
  WriteLn('  U: lines (questions it should NOT pretend to know). No learning during the test.');
  P := ResolvePath(Ask('  test file: '));
  if P = '' then Exit;
  if not FileExists(P) then begin WriteLn('  no such file'); Pause; Exit; end;
  R := Evaluate(Mind, P);
  Write(R);
  Journal('EVALUATE ' + P + ': ' + Trim(Copy(R, Pos('KNOWN', R), 60)));
end;

{ A curriculum file: one instruction per line
    train <file> [times]
    eval  <file>
    sleep
    tune
  The hub runs it and records the learning curve in the journal. }
procedure CurriculumMenu;
var P, Line, Cmd, Arg, R: string; L: TStringList; I, Times, J, Sp: Integer;
begin
  P := ResolvePath(Ask('  curriculum file (e.g. training/curricula/teacher.cur): '));
  if (P = '') or not FileExists(P) then begin if P <> '' then WriteLn('  no such file'); Exit; end;
  L := TStringList.Create;
  try
    L.LoadFromFile(P);
    Journal('CURRICULUM ' + P);
    for I := 0 to L.Count - 1 do
    begin
      Line := Trim(L[I]);
      if (Line = '') or (Line[1] = '#') then Continue;
      Sp := Pos(' ', Line);
      if Sp > 0 then begin Cmd := LowerCase(Copy(Line, 1, Sp - 1)); Arg := Trim(Copy(Line, Sp + 1, MaxInt)); end
      else begin Cmd := LowerCase(Line); Arg := ''; end;
      Times := 1;
      if (Cmd = 'train') and (Pos(' ', Arg) > 0) then
      begin
        Times := StrToIntDef(Trim(Copy(Arg, Pos(' ', Arg) + 1, MaxInt)), 1);
        Arg := Copy(Arg, 1, Pos(' ', Arg) - 1);
      end;
      WriteLn('  >> ', Line);
      if Cmd = 'train' then
        for J := 1 to Times do
        begin
          R := TrainFile(Mind, ResolvePath(Arg));
          if J = Times then Write(R);
          Journal(Format('  train %s (%d/%d)', [Arg, J, Times]));
        end
      else if Cmd = 'eval' then
      begin
        R := Evaluate(Mind, ResolvePath(Arg));
        Write(Copy(R, Pos('  KNOWN', R), MaxInt));
        Journal('  eval ' + Arg + ': ' + Trim(StringReplace(Copy(R, Pos('  KNOWN', R), MaxInt), #10, ' ', [rfReplaceAll])));
      end
      else if Cmd = 'sleep' then begin Write(Sleep_(Mind)); Journal('  sleep'); end
      else if Cmd = 'tune' then begin R := SelfTune(Mind); Write(R); Journal('  tune'); end
      else WriteLn('  unknown instruction: ', Cmd);
    end;
    Dirty := True;
  finally L.Free; end;
  Pause;
end;

procedure JournalView;
var P: string; L: TStringList; I: Integer;
begin
  P := ProfileDir + Profile + '.journal';
  if not FileExists(P) then begin WriteLn('  journal empty'); Exit; end;
  L := TStringList.Create;
  try
    L.LoadFromFile(P);
    I := L.Count - 30; if I < 0 then I := 0;
    WriteLn('  JOURNAL ', P, ' (last 30 of ', L.Count, ')');
    for I := I to L.Count - 1 do WriteLn('  ', L[I]);
  finally L.Free; end;
end;

procedure GenerateMenu;
var T: string; N: Integer;
begin
  T := Ask('  topic (blank = free): ');
  N := StrToIntDef(Ask('  sentences [5]: '), 5);
  WriteLn;
  WriteLn('  ', Generate(Mind, T, N));
  Dirty := True;
end;

procedure RequireMind(var C: string);
begin
  if (Mind = nil) and (Pos(C, 'PQ') = 0) then
  begin
    WriteLn('  Open or create a profile first (P).');
    C := '';
    Pause;
  end;
end;

{ ------------------------------------------------------------------ }
{  main                                                               }
{ ------------------------------------------------------------------ }

{$IFDEF WINDOWS}
{ Windows 10+ consoles understand the screen-clearing escape codes once
  "virtual terminal processing" is switched on; title the window too. }
procedure EnableAnsi;
var H: THandle; Mode: DWORD;
begin
  H := GetStdHandle(STD_OUTPUT_HANDLE);
  if GetConsoleMode(H, Mode) then SetConsoleMode(H, Mode or $0004);
  SetConsoleTitle('PROJECT MIMIC - Control Hub');
end;
{$ENDIF}

procedure Setup;
var Exe: string;
begin
  Home := GetEnvironmentVariable('MIMIC_HOME');
  if Home = '' then
  begin
    { the program's own folder (Windows package), its parent (bin/ in the
      source tree), or the current directory }
    Exe := ExpandFileName(ExtractFilePath(ParamStr(0)));
    if DirectoryExists(IncludeTrailingPathDelimiter(Exe) + 'training') then Home := Exe
    else
    begin
      Exe := ExpandFileName(ExtractFilePath(ParamStr(0)) + '..');
      if DirectoryExists(IncludeTrailingPathDelimiter(Exe) + 'training') then Home := Exe else Home := GetCurrentDir;
    end;
  end;
  Home := IncludeTrailingPathDelimiter(Home);
  ProfileDir := Home + 'profiles/';
  BackupDir := ProfileDir + 'backups/';
  ExpDir := Home + 'experiments/';
  TrainDir := Home + 'training/';
  ForceDirectories(BackupDir);
  ForceDirectories(ExpDir);
  {$IFDEF UNIX}
  Fancy := IsATTY(StdInputHandle) = 1;
  {$ENDIF}
  {$IFDEF WINDOWS}
  Fancy := GetFileType(GetStdHandle(STD_INPUT_HANDLE)) = FILE_TYPE_CHAR;
  if Fancy then EnableAnsi;
  {$ENDIF}
end;

var
  C: string;
begin
  Setup;
  if (ParamCount >= 1) and FileExists(ProfilePath(ParamStr(1))) then OpenProfile(ParamStr(1));
  while Running do
  begin
    Dashboard;
    C := UpperCase(Ask('  COMMAND> '));
    if C = '' then Continue;
    C := C[1];
    RequireMind(C);
    case C of
      '1': Converse;
      '2': TrainMenu;
      '3': TeachMenu;
      '4': RoleMenu;
      '5': MemoryMenu;
      '6': NeuralMenu;
      '7': ExperimentsMenu;
      '8': begin Write(Sleep_(Mind)); Journal('SLEEP'); Dirty := True; Pause; end;
      '9': begin Write(SelfTune(Mind)); Journal('SELF-TUNE'); Dirty := True; Pause; end;
      'E': begin EvaluateMenu; Pause; end;
      'G': begin GenerateMenu; Pause; end;
      'C': CurriculumMenu;
      'J': begin JournalView; Pause; end;
      'P': ProfilesMenu;
      'B': BackupsMenu;
      'S': begin SaveMind('manual'); Pause; end;
      'Q': Running := False;
    end;
  end;
  Running := True;
  CloseMind;
  WriteLn('  MIMIC hub closed.');
end.
