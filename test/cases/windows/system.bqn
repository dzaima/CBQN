# •file.Parent
•file.Parent "/foo/bar/baz" %% "/foo/bar/"
•file.Parent "/foo/bar/baz///" %% "/foo/bar/"
•file.Parent "/foo" %% "/"
•file.Parent "/" %% "/"
•file.Parent "\" %% "\"

•file.Parent "A:/" %% "A:/"
•file.Parent "A:////" %% "A:/"
•file.Parent "A:/foo/" %% "A:/"
•file.Parent "A:/foo///" %% "A:/"
•file.Parent "A:/foo/bar/baz" %% "A:/foo/bar/"

•file.Parent "A:" %% "A:.\"
•file.Parent "A:foo" %% "A:.\"
•file.Parent "A:foo/bar" %% "A:foo/"

•file.Parent "//" %% "//"
•file.Parent "//server" %% "//server\"
•file.Parent "//server/" %% "//server/"
•file.Parent "//server/share" %% "//server/share\"
•file.Parent "//server/share/" %% "//server/share/"
•file.Parent "\\server\share\" %% "\\server\share\"
•file.Parent "//server/share/\" %% "//server/share/"
•file.Parent "//server/share////" %% "//server/share/"
•file.Parent "//server/share/foo" %% "//server/share/"
•file.Parent "//server/share/foo/bar//" %% "//server/share/foo/"

# •file.At
•file.At⟜"\abc\def\"¨  ""‿"/"‿"foo/bar"‿"/foo/bar"‿"/foo/bar/" %% 5⥊<"\abc\def\"
•file.At⟜"/abc/def/"¨  ""‿"/"‿"foo/bar"‿"/foo/bar"‿"/foo/bar/" %% 5⥊<"/abc/def/"
•file.At⟜"Z:/abc/def/"¨""‿"/"‿"foo/bar"‿"/foo/bar"‿"/foo/bar/"‿"A:foo"‿"A:/foo"‿"//?/foo/bar/" %% 8⥊<"Z:/abc/def/"
•file.At⟜"//?/ab/cd/"¨ ""‿"/"‿"foo/bar"‿"/foo/bar"‿"/foo/bar/"‿"A:foo"‿"A:/foo"‿"//?/foo/bar/" %% 8⥊<"//?/ab/cd/"

"" •file.At "abc\def\" %% "abc\def\"
"a" •file.At "abc/def/" %% "a\abc/def/"
"/" •file.At "abc\def\" %% "/abc\def\"
"foo/bar" •file.At "abc\def\" %% "foo/bar\abc\def\"
"foo/bar/" •file.At "abc\def\" %% "foo/bar/abc\def\"
"/foo/bar/" •file.At "abc\def\" %% "/foo/bar/abc\def\"

"Z:" •file.At "baz" %% "Z:baz"
"Z:" •file.At "baz/abc" %% "Z:baz/abc"
"Z:" •file.At "/abc/def" %% "Z:/abc/def"
"Z:" •file.At "/abc/def/" %% "Z:/abc/def/"

"Z:foo/bar"  •file.At "baz/abc" %% "Z:foo/bar\baz/abc"
"Z:foo/bar/" •file.At "baz/abc" %% "Z:foo/bar/baz/abc"
"Z:foo/bar"  •file.At "/abc\def" %% "Z:/abc\def"
"Z:foo/bar"  •file.At "\abc\def\" %% "Z:\abc\def\"

"Z:/foo/bar"  •file.At "baz/abc" %% "Z:/foo/bar\baz/abc"
"Z:/foo/bar/" •file.At "baz/abc" %% "Z:/foo/bar/baz/abc"
"Z:/foo/bar"  •file.At "/abc\def" %% "Z:/abc\def"
"Z:/foo/bar"  •file.At "\abc\def\" %% "Z:\abc\def\"

"//" •file.At "\abc\def" %% "/\abc\def"
"//server" •file.At "\" %% "//server\"
"//server/" •file.At "\" %% "//server\"
"//server/share" •file.At "\" %% "//server/share\"
"//server/share/foo/bar" •file.At "\" %% "//server/share\"

"//" •file.At "abc\def" %% "//abc\def"
"//server/share" •file.At "abc\def" %% "//server/share\abc\def"
"//server/share/" •file.At "abc\def" %% "//server/share/abc\def"
"//server/share/foo/bar" •file.At "\abc\def" %% "//server/share\abc\def"
"//server/share/foo/bar" •file.At "abc/def" %% "//server/share/foo/bar\abc/def"
"//server/share/foo/bar/" •file.At "abc/def" %% "//server/share/foo/bar/abc/def"

!"•file.At: Drive-specific relative paths not supported" % "" •file.At "C:baz"
!"•file.At: Drive-specific relative paths not supported" % "C:/foo/bar" •file.At "C:baz"
!"•file.At: Drive-specific relative paths not supported" % •file.At "C:baz"
!"•file.At: Drive-specific relative paths not supported" % f←•BQN "•file.At" ⋄ F "C:foo/bar"
!"•file.At: Using relative path with no absolute base path known" % f←•BQN "•file.At" ⋄ F "/foo/bar"
f←•BQN "•file.At" ⋄ F¨ "C:/foo/bar"‿"\\"‿"//foo/bar/baz" %% "C:/foo/bar"‿"\\"‿"//foo/bar/baz"

# •file.RealPath
%DEF _noWinError {𝔽⎊{𝕊: !(∧`·¬·»≠↑""": "⊸⍷)⊸/ •CurrentError@}}
!"Failed to resolve ""C:\Users\file that doesn't exist""" % •file.RealPath %USE _noWinError "C:\Users\file that doesn't exist"

%DEF rmdir Rmdir ← {•file.Exists 𝕩? !∧´𝕩≠'"' ⋄ ⊑{verbatim⇐1}•SH⟨"cmd","/d /e:on /v:off /s /c ""rmdir """∾𝕩∾""""""⟩; 0} •file.At
%USE rmdir ⋄ Rmdir "testdirNested" %% 0
¯22↑•file.Createdir "testdirNested" %% "\testDir\testdirNested"
¯8↑•file.RealPath "testdirNested/.././" %% "\testDir"

# •SH
!"•SH: Failed to resolve program ""this program should hopefully not exist in PATH""" % •SH ⟨"this program should hopefully not exist in PATH"⟩
!"Expected character" % •SH ⟨"sort", 'a'‿@‿2⟩
!"•SH: 𝕩 must not contain null characters" % •SH ⟨"foo"∾@⟩
!"•SH: 𝕩 must not contain null characters" % •SH ⟨"sort", "123"∾@⟩
!"•SH: Program name must not be empty" % •SH ⟨""⟩
!"•SH: Program name must not contain quotes" % •SH ⟨"foo""bar"⟩
!"•SH: Program name must not end with a backslash" % •SH ⟨"foo\"⟩
!"•SH: Program name must not end with a dot" % •SH ⟨"foo.."⟩
!"•SH: Program name must not end with a space" % •SH ⟨"foo ."⟩
!"•SH: Program name must not end with a dot" % •SH ⟨".\foo."⟩
!"•SH: 𝕩 must be ⟨program, argString⟩ in verbatim mode" % {verbatim⇐1} •SH ⟨"foo"⟩
!"•SH: 𝕩 must be ⟨program, argString⟩ in verbatim mode" % {verbatim⇐1} •SH ⟨"foo", "bar", "baz"⟩

%DEF batch Batch ← {p←⊑𝕩 ⋄ p •FLines ⟨"@echo ["∾(@+37)∾"*]", "@exit /b 7"⟩ ⋄ r←𝕨 •SH •file.At⌾⊑ 𝕩 ⋄ ! •file.Remove p ⋄ r}
%USE batch ⋄ Batch ⟨"sh test.CmD", "", "foo bar", "a&b", "!PATH!"⟩ %% ⟨7, "["""" ""foo bar"" ""a&b"" ""!PATH!""]"∾@+13‿10, ""⟩
%USE batch ⋄ Batch ⟨"sh test.bAt", "a""b", "C:\foo bar\"⟩ %% ⟨7, "[""a""""b"" ""C:\foo bar\\""]"∾@+13‿10, ""⟩
%USE batch ⋄ {verbatim⇐1} Batch ⟨"sh test.cmd", "one two three"⟩ %% ⟨7, "[one two three]"∾@+13‿10, ""⟩

!"•SH: Batch command line must not contain @+37 due to cmd.exe restrictions" % •SH ⟨".\test.Cmd", "100"∾@+37⟩
!"•SH: Batch command line must not contain @+13 due to cmd.exe restrictions" % •SH ⟨".\test.BAT", "a"∾(@+13)∾"b"⟩
!"•SH: Batch command line must not contain @+10 due to cmd.exe restrictions" % •SH ⟨".\test.cmD", "a"∾(@+10)∾"b"⟩
