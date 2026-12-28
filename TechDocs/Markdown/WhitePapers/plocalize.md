# 8 Localizing GEOS Programs

This document describes how to use the *Resource Editor* tool (in short: *ResEdit*)
to translate programs or libraries from
English into another language. In the second section, you will find guidelines to
help you ensure that the translation is accurate and conforms to the GEOS guidelines.

Further information can be found here

- Tools Book, [Chapter 8: Resource Editor](../Tools/tresed.md#8-resource-editor): A
  complete description of the Resource Editor tool.
- Concepts Book, [Chapter 8: Localization](../Concepts/clocal.md#8-localization): A
  description of how to design your program code so that it is easily localizable.
- The file [readme-trans.txt](../../../Tools/build/product/bbxensem/Trans/readme-trans.txt)
 (in the folder %ROOT_DIR%/Tools/build/product/bbxensem/Trans) describes the technical background
  of translating PC/GEOS into another language and how to proceed if you
  want to do it locally.

## 8.1 Preparation

- We need 3 PC/GEOS installations

  - The **source installation**: This is where the files to be translated are located.

    Example: **D:\Trans\Source**
  - The **target installation**: This is where *ResEdit* saves the translated files.

    Example: **D:\Trans\Target**
  - The **working installation**: This is where *ResEdit* is located. During translation,
    this is the active GEOS installation.

    Example: **D:\ENSEMBLE**

   In an ideal world, the source installation is in the source language (English) and
   the target installation is in the target language. In practice, it is sufficient to
   simply copy your working installation twice.

- Start *ResEdit* in the working installation. In the "Project" menu, specify the
   source installation (Source Directory) and the target installation (Target Directory).
   The paths are saved in the GEOS.INI file.

## 8.2 Important Terms

- **Resource** and **Chunk**

  GEOS manages memory in blocks, which are also referred as resources.
  A chunk is an area within a memory block that contains specific data - such as text or
  a graphic - and can be addressed by a name
 . All translatable text is located in chunks.

  **Moniker**

  A short text that serves as the visual name for objects such as menu items, button labels,
  and dialog box options.

- **EC** stands for "Error Checking."

  The EC version contains additional code for error checking. It **cannot** be translated.

- **NC** stands for "Non-Error Checking."

  The NC version is the standard version. It can be translated.

## 8.3 Files for Translation

Various files are involved in the translation process. Here is an overview of which files
these are, what their purpose is, and where they should be stored

| File | Purpose and Content |
| --- | --- |
| *ResEdit* | Program for translating geodes |
| | *Location*: Working installation |
| `.geo` file | The geode to be translated. It is created by the compiler. It must be the NC version, i.e., a version without "EC" in the name. |
| | *Location*: Source installation, at the location where it should be stored later, e.g., `~/SYSTEM` or `~/WORLD/GAMES` |
| `.vm` file | Contains information about what is to be translated, as well as the names of the chunks to be translated. It is created by the compiler. The `.vm` file must always match the `.geo` file. If there is a new version of the `.geo` file, a corresponding new `.vm` file is also required. |
| | *Location*: Source installation, in the same folder as the corresponding `.geo` file. |
| Translation file | Created by ResEdit and serves as ResEdit’s "document." This file contains both the original and translated texts. If a new version of the geode is available (`.geo` and `.vm` files), you can update the file. In that case, only the new or modified chunks need to be retranslated. |
| | *Location*: Your own files: `<working installation>/Document/somewhere`, files from the repository: `~/Tools/build/product/bbxensem/Trans/<target language>`, e.g., `~/Trans/German` |

## 8.4 Workflow

To translate a geode and keep the translation up to date, the following steps are required.
Please note that only the NC version of geode can be translated.

Note on translating directories.

- *ResEdit* cannot be used to translate directory names.
- *ResEdit* does not know what the directory names will be in the localized PC/GEOS version.
  Consequently, it places translated games from `<Target>/WORLD/GAMES` into `<Target>/WORLD/GAMES` as well,
  not, for example, into `<Target>WORLD/SPIELE`.
- Directories are renamed in the localized PC/GEOS version by replacing the @dirname.000 file.

### 8.4.1 Compiling and Creating the .vm File

- The `.vm` and `.geo` files are created when the program is compiled.
- The command `pmake full` automatically generates the NC geode and the `.vm` file.
- Alternatively, the following commands can be used:
  - `pmake -n` (creates the NC geode)
  - `loc -o <geodename>.vm` (creates the `.vm` file)

### 8.4.2 Creating a New Translation

- Copy the NC geode (`.geo`) and the `.vm` file to the correct location in the source installation.
- Start *ResEdit*. The "Create New Translation" dialog will open. If it does not, open it via the File menu.
- Select the geode to be translated. If an error message appears, the `.vm` file may be missing,
  or the `.geo` and `.vm` files may not match.
- A new translation file will be opened.
  - On the left, you’ll see the original text; on the right, the translated text. At this point, both texts are still identical.
  - In the upper-left corner, you can select resources and the translatable chunks.
  - Below the text, you’ll find notes on translating the current chunk, if the programmer has provided any.
    Please follow these notes.
- Save the file with an appropriate name. You can save translation files for your own projects
  anywhere you like; however, translation files that translate a file from the PC/GEOS repository must
  be stored under `~/Tools/build/product/bbxensem/Trans/German` (or ~/Trans/Swedish, etc.).

### 8.4.3 Translating a File and Creating a Translated Geode

- Select the resource in the upper-left corner and click on the chunk to be translated on the right-hand side.
- Translate the text. The translation is saved automatically.
  - @1 and @2 are placeholders for filenames or similar. They must appear in the translation in exactly
    the same number as in the original.
  - Set a keyboard shortcut if one exists in the original.
  - Graphics can be "translated" by pasting a graphic from the clipboard. However,
    the size must match. You must ensure the correct depth yourself.
- Text in the form (Physical Ctrl z) is not translatable text, but a keyboard shortcut. It belongs
  to the moniker above it and can be changed using the "Shortcut" button located below the
  title bar.
- In the File menu, you'll find some important entries you should note.
  - "*Copyright/Screen Saver Module Name*": This item is extremely important if you're translating an options module for
    a Screen Saver. The dialog box explains this in detail.
  - "*New Name and User Notes*": Enter the translated name of the geode and the corresponding
    User Notes here.
  - "*Create New Executable*": Select this option if you want to test your translation. ResEdit creates
    the translated geode in the target installation. The path to the
    new geode matches the path to the original geode exactly. This means that the English path is used.
    A game translated into German will therefore still be located in `<Target>/WORLD/GAMES`,
    not in `<Target>WORLD/SPIELE`.
  - To test the translated geode, you should start the target installation. System Geodes can only be
    tested if you use the target installation.
  - "*Update*" -> "*Update Translation File*" updates the translation file to the latest version.
    Read more about this in the next section.
- The other entries in the "*File*" menu are intended for special operations that will not be discussed here.
- Don’t forget to save the translation file occasionally.

When testing the translated geode, you should pay attention to the following, among other things:

- Keyboard shortcuts. Assigning correct and unambiguous keyboard shortcuts can be
  very time-consuming for large dialog boxes. Also test whether the keyboard shortcuts work.
- Appearance of the dialogs, such as layout and text lengths. Sometimes it may be helpful to
  rewrite the translated text so that the dialog box looks better.

### 8.4.4 Keeping the Translation File Up to Date

Every time you make a change to the code, you should update the translation file.
This applies **even** if you haven't changed any localizable chunks.

It should go without saying that the file is updated whenever you have changed or added a localizable chunk.
If you forget this step when working with System Geodes, the localized PC/GEOS
will contain English text. This should be avoided.

To update the translation file, proceed as follows:

1. Compile the program as described above.
2. Copy the NC `.geo` file and the `.vm` file to their respective locations in the source installation.
3. Launch *ResEdit* and open the translation file.
4. Select "*File*" -> "*Update*" -> "*Update Translation File*". The number of
   chunks that are new, modified, or deleted will be displayed.
5. Translate the new and modified chunks. The "*Filter*" menu is helpful for this. Here you can
   select, for example, to display only new or only modified chunks. All other chunks will be
   hidden.
6. To be on the safe side, check the name and user notes for the translated geode.
7. Generate and test the translated geode as described above.
8. Don’t forget to save the translation file from time to time.

### 8.4.5 Handling Special Cases

*ResEdit* saves both the name of the original geode and the path to the original geode in the
translation file. If either of these changes, you must update the file.

- The original geode has been moved: Select "*File*" -> "*Reset Source Geode Path*".
  There, you must select the moved geode.
- The original geode has been renamed: Update the path to the geode (see the first point;
  select the renamed geode here) and then select: "*File*" -> "*Update*" -> "*Update Geode Name*".
  Here, you must also enter the correct new name.

## 8.5 Language-Specific Notes

The notes listed in [PC/GEOS StyleGuide](pstyleguide.md)—insofar as they pertain to the
translation of texts—are in some cases also applicable to other languages. In such cases,
they should also be followed. Other guidelines, such as the capitalization of monikers,
may not be transferable and would sound odd in those languages.

The following guidelines are intentionally written in the local language because it makes no sense,
for example, to explain aspects of the German or French language in English.

### 8.5.1 Übersetzen ins Deutsche

Hier finden Sie eine kurze Zusammenfassung der wichtigsten relevanten Dinge aus der Styleguide-Datei,
ergänzt um typische Probleme, die beim Übersetzen ins Deutsche auftreten können.

Die folgenden Hinweise sind kein Dogma. Wenn es einen
wirklich guten Grund gibt, sie zu ignorieren, dann tun Sie das.
Die Schreibweise von Monikern sollte allerdings beachtet werden.

**Moniker** (Menü-Einträge, Buttons usw.)

- Der erste Buchstabe wird immer groß geschrieben.
- Ansonsten: Normale Groß-/Kleinschreibung verwenden.
- Keine Leerzeichen am Anfang und am Ende, um die UI zu "überlisten".
- Moniker sind keine Sätze. Sie haben keinen Punkt am Ende.
- Texte kurz halten. Einfach nur
  >Speichern

  Nach Möglichkeit nicht

  >Hier klicken um zu Speichern

**Texte in Dialogen**

- Natürlich sollten Texte sinnerhaltend übersetzt werden. Sinnerhaltend ist aber etwas anderes
  als wörtlich. Vermeiden Sie eine rein "wörtliche" Übersetzung, das klingt meist sperrig und ist
  häufig auch nicht sinnerhaltend. Manchmal
  kann das auch eine sehr "freie" Übersetzung bedeuten, wenn dabei der Inhalt
  nicht verzerrt, sondern verständlicher wiedergegeben wird.

- Nicht immer hält sich das englische Original an die Regeln aus dem Styleguide. Beispielsweise finden
  sich häufig redundante Hinweise in den Dialogboxen. Im folgenden Beispiel ist @1 ein Platzhalter für
  den Dateinamen.
  >Do you wish to save the file "@1" before quitting? Click "Yes" to save the file.
  >Click "No" to quit without saving.

  Überlegen Sie in solchen Fällen, ob es günstiger ist, die Frage einfacher zu formulieren. Die Dialogbox
  enthält ja offensichtlich einen "Ja" und einen "Nein" Button.
  >Möchten Sie das Dokument "@1" vor dem Beenden speichern?

  Der PC/GEOS-Styleguide empfiehlt Formulierungen, die den Nutzer aktiv auffordern, etwas zu tun
  ("aktive Sprechweise").
  > Bitte legen Sie eine CD in Laufwerk E: ein.

  Nicht
  > Im Laufwerk E: sollte sich eine CD befinden.

- Schreiben Sie Abkürzungen möglichst aus
  - nicht **z.B.**, sondern **zum Beispiel** oder **beispielsweise**
  - nicht **usw.**, sondern **und so weiter**

- Benutzen Sie klare Worte und kurze Sätze. Die englischen Originale halten sich nicht immer daran.

**Sonstiges**

- Nicht jedes Wort muss übersetzt werden.
  - Anglizismen sind Teil unserer Sprache. Verwenden Sie ruhig Anglizismen, wenn sie allgemein
    üblich sind.
  - Erfinden Sie keine Worte, wenn es für einen englischen Begriff keinen adäquaten deutschen
    Begriff gibt. Eine eigene Wortschöpfung ist auch nicht verständlicher als der englische
    Begriff. Im Gegenteil, die Wortschöpfung verschleiert häufig den Kern der Sache und sorgt bei
    Lesern, die sich auskennen, eher für Kopfschütteln.
  - Wenn Ihnen spontan keine passende Übersetzung einfällt, ist es möglicherweise eine gute Idee,
    einfach das englische Wort stehen zu lassen. Das gilt insbesondere für Fachtermini.
  - Prüfen Sie, ob die gewählten Übersetzungen im Deutschen tatsächlich die gleiche Bedeutung haben
    wie die englischen Originale. Manche Übersetzungen aus dem Wörterbuch passen einfach nicht.
    Beispiele:
    - **Button** heißt nicht **Knopf**. Knöpfe findet man an der Jacke. Eine korrekte Übersetzung wäre
      Schaltfläche. Da das sehr sperrig ist, würde ich es bei Button belassen.
    - **Trigger** bezeichnet in GEOS Buttons oder Menü-Einträge. Die Übersetzung **Abzug** wäre daher grob falsch.
    - **Row** bedeutet in einer Tabellenkalkulation **Zeile** und nicht Reihe.
    - Einige Worte wie **Sound** müssen in verschiedenen Kontexten unterschiedlich übersetzt werden. Sound
      kann beispielsweise **Ton**, **Töne** (Sound on/off), **Klang** oder **Musik** bedeuten.
      Außerdem ist es eins der Worte, die von den meisten Deutschen ohne Übersetzung verstanden werden.
      "Sound an/aus" ist eventuell angemessener als "Töne an/aus".

- Holen Sie sich Rat, wenn Sie mit einem Thema nicht ausreichend vertraut sind oder sich unsicher
  fühlen. Zwei Beispiele aus der Mathematik und der Chemie:
  - **e to the x** heißt nicht **e zu dem x** und **e to the power of x** ist nicht **e zu der Leistung von x**.
    Beides ist die Formulierung der mathematischen Funktion **e hoch x**.
  - Ein **noble gas** ist kein **adliges Gas**, sondern ein **Edelgas**.
- Prüfen Sie KI-generierte Texte gründlich unter den oben genannten Aspekten. Die KI kennt meist den Kontext
  nicht und ist sehr kreativ beim Erfinden neuer Worte.

[Creating Applications with Multiple Source Files](pmultiplesource.md) <-- &nbsp;&nbsp; [Table of Contents](../papers.md)
