# GLOS rich text (GRT)

GRT is GLOS's own rich-text file format (`.GRT`): Write's documents, and the toolkit's rich-text clipboard. It holds
everything the toolkit's rich-text document (`struct gui_rtext`, include/glos/gui.h; sdk/gui/rtext.c) holds: the text,
its character formats, its paragraph formats and its pictures. A document saved and read again is the same document,
and saved again gives the same bytes. The parity plan's item 1 (docs/v1/toolkit-parity-plan.md) made it, step R2; the
reader and the writer are sdk/gui/rtfile.c (`gui_rtext_load`, `gui_rtext_save` with `GUI_RT_GRT`).

It is UTF-8 text, so that a person can read it, and a line a paragraph, so that two versions of a document compare
line by line (`diff`, `fc`): an edit changes the lines of the paragraphs it touched, and a picture's bytes are at the
file's end, out of the text's way.

## An example

```
GRT 1
# GLOS rich text: docs/v1/grt.md
base serif 16 c=field_text
p kind=h1 | {sans 24 b}Minutes
p | We met on {i}Tuesday{}. The plan is {b u}agreed{}.
p list=bullet left=20 first=-12 | Wire the {c=#c00000}red{} lamp {{first}.
p |
p align=centre | {pic=1}￼{}
picture 1 type=png size=64x48 shown=32x24 bytes=217
 iVBORw0KGgoAAAANSUhEUgAAAEAAAAAwCAYAAABXAvmHAAAAoElEQVR4nO3PQQ0AIBDAsIF/z+AC0hP...
```

## Lines

A file is lines ended by LF; a reader takes CR LF too, and a UTF-8 byte order mark before the first line. Every line
is UTF-8 (a line that isn't, or holds a NUL, makes the file wrong). Each line begins with a word saying what it is:

| Line | What |
|---|---|
| `GRT 1` | The first line: the format and its version. A reader refuses a later version (`GRT 2`), saying so. Words after the version are a later version's and are not kept |
| `# ...` | A comment: not kept. The writer writes one, naming this document |
| (empty) | Nothing: not kept |
| `base ...` | The base: the character format the marks in the text are told against. At most one, before the first paragraph |
| `p ... \| text` | A paragraph: its format's attributes, `\|`, then its text with marks |
| `picture N ...` | A picture, then its bytes in base64 on lines that each begin with a space |
| anything else | A later version's line: kept as it is, with the lines after it that begin with a space, and written back after the base line |

The writer writes the header, the comment, the base, the lines kept, the paragraphs in order, then the pictures.

## Attributes

Attributes are words separated by single spaces: a word alone (`b`, `serif`, `16`) or `key=value`. A value with a
space, a `}` or a `|` in it is quoted: `note="a | b"`, with `\"` and `\\` inside the quotes (the writer never writes
one: only a later version's attributes can need it). An attribute this version doesn't know is kept, in its place among
the format's attributes, and written back after the known ones: a character format's go with the text that has it
(and with what is typed into it), a paragraph's with the paragraph, a picture's with the picture.

### Character formats

| Attribute | What | Base's |
|---|---|---|
| `sans`, `serif`, `mono` | the family (`GUI_FAMILY_`) | always written |
| a number, 4 to 180 | the size: pixels to the em | always written |
| `b`, `i`, `u`, `s`, `sup`, `sub` | bold, italic, underline, strike, raised, lowered (`GUI_RF_`); `-b` and so on turn one off. `sup` turns `sub` off and the other way | those on |
| `c=` | the text's colour: a role of the theme by its name (below), or `#rrggbb` | always written |
| `hl=` | the highlight: `none`, a role, or `#rrggbb` | when not `none` |
| `pic=N` | (marks only) the picture this U+FFFC shows: `picture N`'s, 1 to 999999 | never |

The roles' names: `face`, `face_text`, `field`, `field_text`, `line`, `dim`, `shade`, `dark`, `mark`, `mark_text`,
`chosen`, `chosen_text`, `link`, `desk`, `frame`, `title`, `title_text`, `title_off`, `title_off_text`, `close`, `bar`,
`bar_text`, `bar_on`, `bar_on_text`, `code_keyword`, `code_string`, `code_comment`, `code_number`, `code_type`,
`code_directive`, `error`, `good` (`GLOS_ROLE_`, api.h, in its order). A role's colour is the theme's as it is shown:
text in `field_text` (the default) follows the theme.

**The base** line lists the base's family, size, flags, colour and highlight. Without one, the base is Sans at 13
pixels in `field_text`, no flags, no highlight (a new document's typing format). The writer's base is the one the
file it read had, while some text still has that format exactly; otherwise the format most of the bytes have (the
first in the text, of two with as many), leaving out pictures' formats and those with attributes kept; otherwise the
default. So the base changes only when the text that had it is gone, and the lines don't change with it.

### Paragraph formats

Each attribute is written only when it isn't its default.

| Attribute | What (`struct gui_rpara`) | Default |
|---|---|---|
| `kind=` | `h1`, `h2`, `h3`, `quote`, `code` (`GUI_RB_`); `para` | `para` |
| `list=` | the list's marks: `bullet`, `1`, `a`, `A`, `i`, `I` (`GUI_RL_`); `none` | `none` |
| `depth=` | its level, 0 to 8 | 0 |
| `start=` | a numbered list's first number, 1 to 32767; 0 on from the list before | 0 |
| `align=` | `centre`, `right`, `justify`; `left` | `left` |
| `left=`, `right=` | indents, pixels from the edges, 0 to 4000 | 0 |
| `first=` | the first line's indent from the left one, -left to 4000 | 0 |
| `before=`, `after=` | space above and below, pixels, 0 to 4000 | 0 |
| `line=` | line spacing, per cent of a single line's, 50 to 500 | 100 |
| `tabs=` | tab stops, pixels from the left edge, rising, 1 to 4000, at most 32: `tabs=40,80,120` | none |

Lengths are pixels at 100% (as the sizes are), not points.

## A paragraph's text

After `|` and one space, to the line's end, the paragraph's text, in the base's format until a mark changes it:

| In the text | What |
|---|---|
| `{` attributes `}` | the format from here: the base with these attributes over it |
| `{}` | the base again |
| `{{` | a `{` |
| `{#n}` | the character U+n, n in decimal: the writer writes control characters (below U+0020, and U+007F), U+0085, U+2028 and U+2029 so (programs take some of them for line ends), and a space that ends the paragraph (editors take trailing spaces away). Not U+000A or a surrogate |
| anything else | itself: `}` and `|` need nothing |

The format in force at the line's end is the paragraph's end's: its `\n`'s (what is typed into the paragraph while it
is empty), or for the last paragraph the document's end. The writer writes a mark only where the format changes, and
writes the space after `|` only when the line has text or a mark. A paragraph with no text in the base's format is
`p |`. A document has at least one paragraph: a file with none is an empty document.

**Pictures:** each U+FFFC character in a format with `pic=N` shows picture N. Only U+FFFC may have a picture's format,
and a paragraph's end never has one (either makes the file wrong). A U+FFFC without `pic=` has no picture (shown as an
empty frame). Two U+FFFC may name the same picture: it is written once.

## Pictures

```
picture N type=png size=WxH shown=WxH bytes=L
 base64, 76 characters a line
```

| Attribute | What |
|---|---|
| `N` | its number, 1 to 999999: the writer numbers them 1, 2, 3 ... as the text first names them |
| `type=` | what the bytes are: `png`, `jpeg` ... (1 to 15 small letters and digits) |
| `size=` | its pixels, 1 to 16384 each way |
| `shown=` | its size in the document, pixels (unless said: `size`'s) |
| `bytes=` | how many bytes the base64 gives (it must give that many) |

The bytes are the picture's file as it was given (`struct gui_rpic`'s `data`): the document neither decodes nor
encodes them. A picture the text names that the file doesn't have, a number given twice, or bytes that aren't base64
or aren't `bytes=` long make the file wrong. A picture the text doesn't name is dropped.

## Wrong files

A reader refuses a wrong file whole, saying why and where (`line 12: a format it can't have: 300`), and the document
it was to replace is left as it was. Every number is checked against its range; nothing is clamped. What a later
version adds is kept (attributes, lines); what it changes is refused (another major version, a value out of a range
this version knows).

## What GRT doesn't have (yet)

- **Links** (step R7): a character format's link target will be `link="..."`; a GRT reader before R7 keeps it as an
  attribute it doesn't know.
- **Tables:** none (Write's first version has none, as WordPad).
- **Document properties** (author, page size): a later version's lines (`meta ...`), which this one keeps.
