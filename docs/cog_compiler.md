# The COG compiler

RED compiles COG scripts the way retail Jedi Knight 1.01 and Mysteries of the Sith load them. It tells you whether the
game will load a script at all, and it reports the mistakes the game accepts without a word but that break the script
when it runs. Nothing is run.

- In the app: select a placed COG and choose **Tools > COG Preflight (selected COG)**. The dialog shows the compiler's
  verdict and findings for the chosen game, then the preflight inventory. Tick **Show compiled code** for a listing.
- From the agent: `red-agent cog-compile <file.cog> <jk|mots|ijim|droidworks> [--strict] [--listing]`. MCP: `sed_cog_compile`.

With `--strict`, a loader rejection or any error exits 5 with `ok: false` and `errorCode: "cogCompileErrors"`.
The JSON keeps the source hash, diagnostics, line numbers, handlers, table limits and requested listing. On MCP
the same report appears in an error tool result. Warning-only compilations still succeed.
[Headless level validation](headless_validation.md#placed-cog-scripts) also checks placed scripts in all four profiles from captured archives.

## Four measured registries

Choose the game that will load your script. Use `cog-check` for name availability and `cog-compile` for a listing,
labels, parser diagnostics and handler numbers. Both commands read the source without executing it. MCP clients use
`sed_cog_check` or `sed_cog_compile` with `path` and `game`. A selected COG in the editor starts on its project's
game. The message picker, verb completions, and placement checks also use the project target.

| Game | Target | Distinct verbs | Message names | Analysis |
| --- | --- | ---: | ---: | --- |
| Jedi Knight 1.01 | `jk` | 451 | 41 | Classic loader model and signatures |
| Mysteries of the Sith | `mots` | 538 | 47 | Classic loader model and signatures |
| Indiana Jones and the Infernal Machine | `ijim` | 569 | 48 | Shared grammar and Indy registry |
| Star Wars DroidWorks | `droidworks` | 411 | 49 | Shared grammar and DroidWorks registry |

Each profile has sixteen global floats. `activate` and `activated` both use ID 1. ID 19 means `aim` in Indy and
`autoselect` in DroidWorks. ID 25 means `callback` and `skill` respectively. For ID 41 the two handlers are
`statechange` and `laserhit`. DroidWorks registers `used` before `converse` but assigns IDs 48 and 47.
The picker preserves registration order. The compiler reads the numbers separately.

Try this original fixture in a new file called `part.cog`.

~~~text
symbols
message laserhit
end
code
laserhit:
    DWEnableEscape();
    return;
end
~~~

~~~sh
red-agent cog-check part.cog droidworks --strict
red-agent cog-compile part.cog droidworks --listing
red-agent cog-check part.cog ijim --strict
~~~

The second command returns a handler with `messageId` 41. The last command intentionally exits 5 and keeps both
the absent message and absent call in its JSON report. A spelling in another game cannot satisfy the chosen profile.

`analysisProfile: "shared-grammar"` means RED parsed the source with its shared parser. For these two targets
`loads` describes that parser's decision. The listing, limits and warnings about stack or table behavior describe
the model. Native loading, game-specific argument signatures, global symbol numbering and event delivery require
separate evidence. RED suppresses JK/MotS signature checks and simulated execution for these profiles.

### Indy vectors in code

For `ijim`, a quoted vector can take three numbers, three names or a mix. Separate them with spaces, commas
or both. Declared `int`, `flex` and `float` names are case insensitive. A level can supply different values
to each instance, so check which instance you selected before changing a light's color.

Save this example as `lamp.cog`.

~~~text
symbols
message startup
flex red=0.15
int green local
float blue
vector tint local
end
code
startup:
  tint = 'red, green, blue';
  return;
end
~~~

Run `red-agent cog-compile lamp.cog ijim --listing --strict`. For `sed_cog_compile` use these arguments.

~~~json
{"path":"lamp.cog","game":"ijim","listing":true,"strict":true}
~~~

Look for `pushvector 'red green blue'`. The `indyVectorSyntax` note identifies named or comma-separated
components. RED preserves the names even when the script declares a default such as `0.15`. The
[OpenJedaii parser](https://github.com/CodaLilitari/OpenJedaii/blob/773fb601ba67501962e37e2d55e83ca5ed0ff946/tools/indy/ojIndyVector.h)
reads the values when the instruction executes. Use the [game module](indy.md#playtest-a-rebuilt-cnd)
to check a live instance. The original retail executable's behavior still needs comparison.

If a component is missing, is not finite, or names an unknown symbol or a vector, look for
`vectorUnreadable` on the source line. RED displays zeros for all three components. This is a warning,
so a successful `--strict` result can still contain it. Keep placed values in `(x/y/z)` form. This rule
applies only to quoted vectors in the Indy `code` section. JK, MotS and DroidWorks keep their existing
whitespace and partial-read behavior.

### Event masks

Write `mask=0` to set an explicit zero. A bare `mask`, an empty value or a value without
hex digits produces `maskUnreadable`. RED keeps the previous mask, initially
`0x401`. Both [OpenJedaii](https://github.com/CodaLilitari/OpenJedaii/blob/773fb601ba67501962e37e2d55e83ca5ed0ff946/src/Cog/sithCogParse.c#L895-L925)
and the [Indy module](https://github.com/seelenkuchen/Jones3DEX/blob/989d5546cf05f5151c3e00855424035fc039ca18/Libs/sith/Cog/sithCogParse.c#L806-L843)
scan the number into an initialized field. In one Indy script with a bare `mask`, the module
registered the Thing with mask `0x401`. The [placement check](indy.md#read-an-indy-placement-by-position)
retains the declaration warning. With a verified Indy layout and an exact argument count it
can inspect a bare `mask` by position. Empty or malformed `mask=` values still prevent this
fallback. Check the target engine for actual delivery. The DroidWorks profile uses the shared
compiler rule.

### Disc script checks

The input unit is one case-insensitive archive path per game. Identical files at the same path on the two
Indy discs count once. Different paths can have identical bytes. No game assets are included with RED.

| Target | Paths | Unique SHA-256 | No availability finding | Parsed | Parsed without errors | Handler IDs checked |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| `ijim` | 1,132 | 1,131 | 1,127 | 1,132 | 1,127 | 3,758 |
| `droidworks` | 277 | 277 | 264 | 274 | 250 | 1,153 |

For each file, run both commands without `--strict`. Check the source digest against the original bytes,
check both registry hashes, then compare each registered handler's ID with the game's `messages` map.
Count `availabilityFindings`, `loads` and `errors` independently. The three scripts rejected in the
DroidWorks set contain an extra closing brace, an unclosed block, and an incomplete function call respectively.
None of the sixteen mission JKLs names any of those three scripts. The counts describe the files on these
discs. They say nothing about which script a game loads at runtime.

In the Indy set, 13 scripts contain 20 expressions that use the extended vector syntax. Nineteen have
numeric components with commas. One uses three scalar names. All 20 listings preserve the components
and report the `indyVectorSyntax` note. Handler IDs and addresses match the earlier listings. The 39
`vectorUnreadable` warnings in the DroidWorks set remain separate evidence for that game.

The largest observed Indy script uses 174 reference slots. RED allows 256 for this profile, 63 bytes before
the terminator in a resource default, 32 handlers and 1,024 label slots. See OpenJones3D's
[reference limit](https://github.com/smlu/OpenJones3D/blob/a675b395a5d5cff238332d091368483b849e8b5b/Libs/sith/types.h#L20),
[reference and script layouts](https://github.com/smlu/OpenJones3D/blob/a675b395a5d5cff238332d091368483b849e8b5b/Libs/sith/types.h#L2148-L2171)
and [parser](https://github.com/smlu/OpenJones3D/blob/a675b395a5d5cff238332d091368483b849e8b5b/Libs/sith/Cog/sithCogParse.c#L28).
The shared parser uses conservative JK table sizes for DroidWorks until there is independent evidence
for its limits. Neither profile imports classic argument counts.

### Reproducing the registry tables

The new public inputs contain registrations measured in the two original Windows executables.
[Indy](../tools/cog-registry/ijim-retail.json) and [DroidWorks](../tools/cog-registry/droidworks-retail.json)
record each binary's SHA-256, the distinct spellings, repeated registrations, message IDs and globals.
DroidWorks has 414 verb registrations. `SetInv`, `ChangeInv` and `SetInvAvailable` each occur twice.
Membership counts a name once and makes no claim about which implementation wins. No game scripts or executable
bytes are required to regenerate the tables.

Run `python tools/cog-registry/generate_disc_registry.py --check` from the source root. Omit `--check` to regenerate.
The core recomputes a digest that covers the ordered IDs as well as the names and source identities. Reports carry
`retailBinarySha256` and `registrySourceJsonSha256`. Original JK and MotS tables retain their separate provenance.

## How it reads a classic script

- **The header** is read like the engine's config reader:
  - a line starting with `;` or `#` is a comment, and so is anything after a `#`;
  - lines are lowercased;
  - a line ending in `\` continues on the next;
  - words are separated by spaces, tabs or commas, and `key=value` is split at the first `=`.

  `//` is not a comment in the header: the engine skips a line that starts with it only because the first word
  isn't a type.
- **The code** is lexed and parsed with the retail grammar, and compiled to the engine's opcodes with its jump
  addresses. The grammar and code generation follow OpenJKDF2's reconstruction of the retail compiler (see
  `THIRD_PARTY_NOTICES.md`). In practice:
  - keywords and names are case-insensitive, and `stop` is `return`;
  - `end` ends the code wherever it appears;
  - a number that starts with 0 is octal, so `010` is 8;
  - there is no `break`, `continue` or `switch`;
  - a `for` loop needs all three parts;
  - the code needs at least one statement.

## What it reports for JK and MotS

`loads` is the engine's own verdict. The game refuses a script only when the header is malformed (no `symbols`, no
`end`, no `code`) or the code has a syntax error. For a syntax error RED gives the file line and the line the engine's
console would print, which counts from the line after `code`.

Everything else loads and misbehaves:

| Finding | What the engine does |
|---|---|
| `unknownVerb`, `notAVerb`, `verbShadowed` | Calls nothing. A verb from the other game, a misspelling, or a symbol with a verb's name all end up here. |
| `argumentCount` | Doesn't check. Missing arguments are taken from whatever is on the stack. With extra arguments, the verb takes the last ones and the rest stay on the stack. |
| `noResult` | A verb that returns nothing, used as a value, gives whatever is on the stack. |
| `verbRunsAnother` | In both retail games `ModifyColorEffect` is registered to `FreeColorEffect`'s code: it frees the effect. |
| `assignToVerb`, `assignToMessage` | Overwrites the global entry for every script until the game restarts. |
| `undefinedLabel` | `goto` or `call` to a missing label jumps to address -1. |
| `unknownMessage`, `handlerTableFull` | Skips the declaration, so the handler never runs. |
| `labelOnGlobalName` | A label named after a message the script doesn't declare never runs. Its address is also kept in a slot that belongs to the global name. |
| `symbolTableFull` | A script holds 256 symbols, counting every string literal. Past that, names compile to the wrong symbol. |
| `linkTableFull`, `linkTableOverrun` | 128 linked symbols. Past that, resources are skipped, and variables are written past the table. |
| `labelTableOverrun` | JK has 512 label slots and MotS 1024, one per symbol and per `if`, `else`, `while` and `for`. Past that, the engine writes past the table. |
| `forWithoutCondition` | `for (a; ; c)` tests whatever is left on the stack. An empty stack reads as -1, which is true, so the loop runs until a stray 0 ends it, and without a sleep the game freezes. |
| `undeclaredNeverSet` | An undeclared name that is never assigned is always 0. |

Warnings and notes cover the rest:

- an int default in hex reads as 0;
- a vector default is ignored;
- vectors the engine can't read;
- statements with no effect (`x == 1;`);
- unclosed strings;
- characters the engine ignores;
- duplicate symbols and labels;
- messages without a handler.

## Verb signatures

A verb's arguments and result come from OpenJKDF2's reimplementation of that verb. The verb pops its arguments last
first, so the order of its pops, reversed, is its argument list. The measured retail registries decide which code
each name runs. Names that share one function in a retail executable share a signature, and that is how the
`ModifyColorEffect` bug shows up.

`tools/cog-registry/generate_cog_verb_signatures.py` regenerates the table, and the core tests check its digest.
Verbs whose argument count depends on a run-time setting have no fixed count, and RED doesn't check their arguments.
The only one is MotS's `jkPrintUNIVoice`.

## Checked against real scripts

Of the stock scripts:

- **JK:** all 543 load.
- **MotS:** 784 load.

Six MotS scripts don't load, and each is really broken:

- five have a syntax error (missing parentheses, a missing semicolon or a `break`);
- one has a stray byte before its header.

The stock scripts also contain bugs of the kinds in the table above, for example:

- `VectorSub(GetThingPos(GetLocalPlayerThing(), senderref))`;
- `jkEndLevel()` with no argument;
- `StopKey` with two arguments instead of three;
- a script that assigns to `randvec`;
- a misspelled `GetLocalPPlayerThing`.

A private research corpus of about 25,000 distinct community scripts compiles in about 11 seconds. Of these, 2% don't
load, and the cases sampled were all real errors.

## Not covered

- Running scripts: see [the COG runtime](cog_runtime.md).
- Type checks beyond literals passed where a verb wants a different kind.
- Native loading, verb signatures and gameplay for Infernal Machine and DroidWorks.
- Global symbol numbers in the listing are RED's own numbering, not the engine's.
