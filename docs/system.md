# Supported standard system values

See [the BQN specification](https://mlochbaum.github.io/BQN/spec/system.html) for full descriptions of the following values.

| function      | notes |
|---------------|-------|
| `•BQN`        | |
| `•ReBQN`      | Supported options: `repl`; `primitives`; `system` except `"safe"`; plus [extensions](#rebqn) |
| `•primitives` | |
| `•_while_`    | |
| `•Import`     | |
| `•state`      | |
| `•args`       | |
| `•path`       | |
| `•name`       | |
| `•wdpath`     | |
| `•Exit`       | |
| `•file`       | Fields: `path`, `At`, `List`, `Bytes`, `Chars`, `Lines`, `Type`, `Exists`, `Name`, `Parent`, `MapBytes`, `CreateDir`, `RealPath`, `Rename`, `Remove`, `Created`, `Modified`, `Accessed`, `Size` |
| `•FChars`     | |
| `•FBytes`     | |
| `•FLines`     | |
| `•Out`        | |
| `•Show`       | |
| `•Repr`       | |
| `•Fmt`        | |
| `•ParseFloat` | Should exactly round floats with up to 17 significant digits, but won't necessarily round correctly with more |
| `•term`       | Fields: `Flush`, `RawMode`, `CharB`, `CharN`, plus extensions (see [•term](#term)) |
| `•SH`         | See [•SH](#sh) |
| `•FFI`        | see [FFI](#ffi); also `•foreign` |
| `•platform`   | |
| `•Type`       | |
| `•Glyph`      | |
| `•Decompose`  | |
| `•ns`         | |
| `•HashMap`    | |
| `•UnixTime`   | second-level precision |
| `•MonoTime`   | up to nanosecond level precision, depending on system support |
| `•Delay`      | |
| `•_timed`     | |
| `•math`       | Fields: `Acos`, `Acosh`, `Asin`, `Asinh`, `Atan`, `Atan2`, `Atanh`, `Cbrt`, `Comb`, `Cos`, `Cosh`, `Erf`, `ErfC`, `Expm1`, `Fact`, `GCD`, `Hypot`, `LCM`, `Log10`, `Log1p`, `Log2`, `LogFact`, `Sin`, `Sinh`, `Sum`, `Tan`, `Tanh`; `⁼` supported for trigonometry functions and between `Expm1` & `Log1p` |
| `•MakeRand`   | **not** cryptographically secure (uses wyhash currently); Result fields: `Range`, `Deal`, `Subset` |
| `•rand`       | seeds with system time (can be hard-coded by setting the C macro `RANDSEED`), same algorithm as `•MakeRand` |
| `•bit`        | input elements must be valid (e.g. `8‿1•bit._cast ⋈255` results in unspecified behavior), and converting an input of a signaling NaN bit pattern to float is undefined behavior |

# CBQN-specific system values and extensions

## `•ReBQN`

### System values

The `system` option can include elements defining new system values, provided as `"name"‿value`.  
Note that this can be different from a plain inherited system value, for example:
```bqn
f ← •ReBQN {system ⇐ ⟨"args"⟩}
⟨@, @, "hello"⟩ F "•args" # gives "hello"

g ← •ReBQN {system ⇐ ⟨"args"‿•args⟩}
⟨@, @, "hello"⟩ F "•args" # effectively ignores the provided args in 𝕨, always giving the •args of the outer script
```
There's currently no way to define custom dynamically-generated system values.

### Source remapping

A `Remap` option can be supplied for remapping the input string (which need not be valid BQN code) to BQN code to actually evaluate, while retaining the original input as the source displayed in stacktraces or similar.

`Remap` will be called with with the input string as `𝕩`, and the provided state `•args` value as `𝕨`.

The result should be a namespace, which can have these fields:

- `code`: BQN code to actually evaluate
- `map`: source mapping: a two-item list of `≠remapResult.code`-item lists, giving a source range (start included, end excluded) for each code character to map to
- `args`: a replacement value for `args`; this allows passing in additional custom information besides the input source to the remapper, while allowing `•args` to remain unchanged

Example with hard-coded values for evaluating `two plus args` as `2+•args`:

```bqn
eval ← •ReBQN {
   Remap ⇐ { 𝕨𝕊𝕩:
      ! 𝕩 ≡ "two plus args" # what this example is made for; in typical code you'd use this (and/or arguments provided in 𝕨) to compute the result code/map
      code ⇐ "2+•args" # the code that will be evaluated
      map ⇐ ⟨
         #2  +   •  a  r  g  s  # what this mapping is for
         ⟨0, 4,  9, 9, 9, 9, 9⟩ # start indices in "two plus args", inclusive
         ⟨3, 8, 13,13,13,13,13⟩ #   end indices in "two plus args", exclusive
         #                                          01234567890123
      ⟩
   }
}

•Show ⟨@,@,10⟩ Eval "two plus args" # 2+10 → 12
•Show ⟨@,@, ∘⟩ Eval "two plus args" # error from trying to do arithmetic with a modifier; should give a stacktrace pointing to "plus" in "two plus args"
```

Using a custom `•args`, same example as above:
```bqn
eval ← •ReBQN {
   Remap ⇐ { ⟨codeToEvaluate, exampleMapping, realArgs⟩ 𝕊 𝕩:
      code ⇐ codeToEvaluate
      map ⇐ exampleMapping
      args ⇐ realArgs
   }
}

config ← {
   codeToEvaluate ⇐ "2+•args"
   exampleMapping ⇐ ⟨0‿4‿9‿9‿9‿9‿9, 3‿8‿13‿13‿13‿13‿13⟩
   realArgs ⇐ 10
}
•Show @‿@‿config Eval "two plus args" # 2+10 → 12
```

## `•term`

`•term.OutRaw` and `•term.ErrRaw` output the given bytes directly to the specific stream, without any trailing newline. May be removed once a proper interface for stream I/O has been made.

## `•GetLine`

Ignores its argument and returns one line of stdin.

Might be removed, moved, or renamed in the future.

## `•Hash`

Get the hash of `𝕩`.

Monadically, use the global secret value which will differ between CBQN sessions.

Dyadically, use the integer left argument as the seed. Will be the same between multiple CBQN sessions, but may change between CBQN versions.

## `•Cmp`

Compare arguments. Equal to `((⊑⍋-⍒)⋈)`.

## `•FromUTF8`

Convert the argument UTF-8 byte array (or character array consisting of codepoints 0-255) to a string.

May be removed or renamed in the future.

## `•ToUTF8`

Convert the argument character list to a UTF-8-encoded byte array, represented as a list of characters with codepoints 0-255.

May be removed or renamed in the future.

## `•CurrentError`

Get the current error message while within the catch side of `⎊`. Dynamically-scoped.

Argument must not be a namespace, as that is reserved for future extensions.

## `•internal`

Namespace of various internal functions. May change at any time.

| name                          | description |
|-------------------------------|-------------|
| `•internal.GC`                | Run a garbage collection cycle |
| `•internal.Type`              | Name of the internal type for an object |
| `•internal.ObjFlags`          | Monadically, get the flags of `𝕩`. Dyadically, set the flags of `𝕩` to `𝕨`. |
| `•internal.ElType`            | Element size type identifier; see `enum ElType` |
| `•internal.Keep`              | Require the argument to stay alive up to this point in the program. Returns the argument, but without signaling to possible optimizations that the input and output will be equal |
| `•internal.PureKeep`          | `•internal.Keep` but marked as a pure function |
| `•internal.PureShow`          | `•Show` but marked as a pure function (which it isn't, but it's useful for debugging) |
| `•internal.Refc`              | Reference count of the argument, if it's heap-allocated |
| `•internal.IsPure`            | Whether the vm considers the argument pure (i.e. it can execute it safely for computing fills) |
| `•internal.Info`              | General internal info about the object; a left argument of `1` gives more details |
| `•internal.HeapDump`          | Create a heap dump file; saves to `•wdpath`-relative path `𝕩` or `CBQNHeapDump` if `𝕩` isn't an array |
| `•internal.HeapStats`         | If argument is `@`, returns `⟨total heap size ⋄ used heap size⟩`. If argument is a string, prints the equivalent of `)mem the-string` |
| `•internal.HasFill`           | Returns whether the argument has a fill element (may give `0` even if `1↑0⥊𝕩` doesn't error in some CBQN configurations) |
| `•internal.WithFill`          | Return an array with the elements & shape of `𝕩`, but with the fill element set to (the fill version of) `𝕨` |
| `•internal.Squeeze`           | Try to convert the argument to its most compact representation; result may have fill updated to `0` or `' '`. (input is left unchanged) |
| `•internal.DeepSqueeze`       | Try to convert the argument and all its subarrays to its most compact representation, but without changing fill; won't squeeze namespace fields |
| `•internal.ListVariations`    | List the possible type variations of the argument array |
| `•internal.Variation`         | Convert `𝕩` to the variation specified in `𝕨` |
| `•internal.ClearRefs`         | Clear references `•internal.Variation` made for `*Inc` variations |
| `•internal.Unshare`           | Get a unique, reference count 1 version of the argument; recursively unshares array items but leaves atoms (incl. namespace fields, derived modifier operands) unchanged |
| `•internal.EEqual`            | Exactly equal (`𝕨≡𝕩` but NaN equals NaN) |
| `•internal.Indistinguishable` | Semantically indistinguishable (`•internal.EEqual`, plus checking fills) |
| `•internal.Temp`              | Place to test new features or temporarily expose some internal function |
| `•internal.Properties`        | Various build properties |
| `•internal.Validate`          | Validate that `𝕩` has correct flags set |
| `•internal.NativePrint`       | Print `𝕩` using the native formatter; default `𝕨` is `1`; if `2|𝕨`, add a trailing newline; `⌊𝕨÷2` determines where to print to: 0→stdout, 1→stderr, 2→logfile |
| `•internal.XOpt`              | Equivalent to a command-line argument of `-X<𝕩>` or `-X<𝕩>=<𝕨>`; note that some of the options may break or not function properly if set with this if they expect to be set before CBQN initialization! |

# FFI

(also see [general BQN documentation](https://mlochbaum.github.io/BQN/doc/ffi.html) and [specification](https://mlochbaum.github.io/BQN/spec/system.html#foreign-function-interface-ffi))

The supported types are:
- primitive scalars `i8`, `i16`, `i32`, `i64`, `u8`, `u16`, `u32`, `u64`, `f32`, `f64`, `*`, and some aliases (`ulong`, `ilong`, `usize`, `isize` for C `long` & `size_t` & `ssize_t`);
- conversions of primitive scalars (e.g. `u64:i32`, `*i64:i32`, `*:i8`, `usize:u1`), valid conversions being `:u1`, `:i8`, `:i16`, `:i32`, `:c8`, `:c16`, `:c32`;
- `bool` (C `bool`), and `a` (which maps to `BQNV` from [bqnffi.h](../include/bqnffi.h));
- arrays `[n]T` or structs `{T,U,V,...}` or pointers `*T` of the above, arbitrarily nested (e.g. `*f64`, `*i8:c8`, `[2]{i32,*i8,*{*i8,[3]f32,{f64,f32},**i32:i8}}`);
- `&T` / `⥊T` / `&·T` / `⥊·T`, which can only be used in function arguments, only at top level, potentially through structs (e.g. `"&i8"` and `"{&i8,&{f32,[2]i32}}"` are allowed as arguments, but `[2]&i32` or `*{⥊i32}` aren't); pointers within the element type of these can only be passed pointer objects, not direct arrays.

For `u64` and `i64` (and `ulong`/`usize`/etc on platforms where those are 64-bit), supplying or receiving a value `v ≥ 2⋆53` (or `v ≤ -2⋆53` for `i64`) will result in an error; a conversion (e.g. `i64:u1`, `u64:i32`) must be used if desiring to handle such values.

`•foreign` contains:
- `•foreign.Function`: dyadically, same as `•FFI`; monadically, takes a pointer object instead of a symbol name
- `𝕨 •foreign.Pointer type‿name`: pointer to symbol `name` in shared library `𝕨`
- `𝕨 •foreign.Value type‿name`: equivalent to `(𝕨 •foreign.Pointer type‿name).Read 0`
- `•foreign.null`: untyped null-pointer
- `•foreign.Sizeof type`: size, in bytes, of the given type
- `•foreign.ReadBytesTo0`, `•foreign.ReadCharsTo0`: read a null-terminated string ("C string") from pointer `𝕩`, either as bytes or UTF-8; optionally taking `𝕨` as the maximum length to read (erroring if there's no null byte in the first `𝕨` bytes)

Additionally, `𝕨` of `•FFI` / `•foreign.Function` / `•foreign.Pointer` / `•foreign.Value` can be `↑‿"libfoo.so"` to find the library via a platform-specific automatic mechanism, as opposed to it being a `•path`-resolved path when it's a string.

# `•SH`

The left argument can be a namespace, providing additional options.

Accepted fields:

- `stdin⇐"abcd"` passes in stdin to the program; by default, it will be UTF-8 encoded.
- `raw⇐1` will make stdout/stderr return raw bytes (represented as characters with codepoints 0 to 255), and, if given, interpret stdin as such too.
- `verbatim⇐1` (only for Windows, ignored elsewhere) skips argument quoting. `𝕩` must be `⟨program, argString⟩`. See below.

```bqn
   ¯1↓1⊑{stdin⇐@+20‿100‿200‿250,raw⇐1} •SH ⟨"xxd"⟩
"00000000: 1464 c8fa                                .d.."
   @-˜ 1⊑{raw⇐1} •SH ⟨"printf", "\x00\x80\xff\xfe\xee"⟩
⟨ 0 128 255 254 238 ⟩
```

These `•SH` extensions may change in the future if a different interface is standardized.

## `•SH` on Windows

`CreateProcessW()` on Windows uses a single string as the command line. By default, `•SH` applies conventional argument quoting to every item in `𝕩`. With `verbatim⇐1`, `𝕩` must be exactly `⟨program, argString⟩`: `argString` is a single string, which is appended after the quoted program name and a space, without quoting or escaping. This is useful for programs that parse their command line themselves (e.g. `cmd.exe`).

The first item of `𝕩` is the program name. `•SH` resolves it the same way with or without `verbatim⇐1`:

- If the name contains `\` or `/`, `•SH` uses the given path without searching `PATH` or adding an extension.
- Otherwise, it is a bare name. `•SH` searches the directories in `PATH` in order and uses the first matching file. `•SH` appends `.exe` if the name contains no dot. A single trailing dot suppresses this and is removed before lookup. For example, `"foo"` looks for `foo.exe`, `"foo."` looks for `foo`, and `"foo.com"` looks for `foo.com`. `•SH` doesn't recognize `PATHEXT`.

After removing any trailing dot from a bare name, the program name must not be empty, must not contain `"`, and must not end in a dot, space, or backslash. No item of `𝕩` may contain a null character.

If the program name ends with `.bat` or `.cmd`, it is a batch file. Unless `verbatim⇐1` is specified, `•SH` applies special quoting for `cmd.exe` and rejects percent signs (`'%'`), carriage returns (`@+13`), and line feeds (`@+10`) anywhere in the command line.
