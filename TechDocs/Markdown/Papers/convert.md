# Migration von Programmen zum aktuellen SDK

Das aktuelle PC/GEOS SDK setzt den Watcom C-Compiler voraus während das ältere,
DOS-basierte SDK den Borland 4.5 Compiler voraussetzte. Dadurch ergeben sich
einige Änderungen, die man am Code vornehmen muss, damit das Programm compilert
erden kann und läuft.

## 1 Datei- und Verzeichnisnamen

- Die Dateiendungen `.goc` und `.goh` müssen kleingeschrieben werden.
- Die Name der folgenden Dateien müssen vollständig klein geschrieben werden
  - die `.gp` z.B. `iconed.gp`.
  - die `.rev` z.B. `iconed.rev`.
  - die Datei `local.mk`
  
- Hinweise:
  - Die Groß/kleinschreibung der Namen der Code-Dateien ist egal. Kleinschriebung
    oder gemischte Schriebweise mit einem Kleinbuchstaben am Anfang sollte
    bevorzugt werden.
  - Haupt- und Unterordner sollten als Substantive benannt werden,
    nur `UI` wird vollständig großgeschrieben:

        Instf/Main
        Instf/Art
        Instf/UI

## 2 Die GP-Datei

- Die Groß- und Kleinschreibung der Ressourcennamen und der exportierten Klassen
  muss derjenigen in der UI-Datei entsprechen.
- Bei Libraries werden exportierte Routinen großgeschrieben.
- Hinweise:
  - Ein `platform`-Statement sollte vermieden werden. Verwenden Sie ein `platform` Statement
    nur, wenn Sie eine Kompatibilität mit früheren GEOS-Versionen wünschen, z.B. mit
    Breadbox 4.1.3, die sich auf andere Weise nicht herstellen lässt.

## 3 Die local.mk Datei

- Copyright-Hinweis in `LINKFLAGS`
  - Der Copyright-Hinweis ist in Anführungszeichen setzen, `\20` sind durch normale
    Leerzeichen ersetzen.

        LINKFLAGS += -N "Made for freeGEOS"

- C-Compiler Flags `XCCOMFLAGS`
  - Alle Borland-spezifischen Flags müssen entfernt werden. Insbesondere die
    Flags `-d` und `-dc` führen zu seltsamen oder irreführenden Compilerfehlern.
  - Spezielle Compilerflags sind nicht erfoderderlich. Insbesondere die nützlichen
    Flags `-zc`  (String-Konstanten, im Code-Segment ablegen, nicht in der dgroup)
    und -zdp (DS zeigt auf die dgroup, erlaubt globale Variablen in Libraries) sind per default gesetzt.

## 4 GOC-Dateien

- Umlaute und Sonderzeichen

  In VisMonikern (z.B.`GI_visMoniker`) müssen Zeichen mit einem Code größer als 0x80
  (z.B deutsche Umlaute) durch ihre Hexadezimaldarstellung ersetzt werden. Es wird empfohlen,
  dies in allen Texten (`chunk char`, `GTXI_text` usw.) zu machen.

  Folgt auf eine Hexadezimaldarstellung ein Zeichen, das selbst eine
  Hexadezimalziffer ist, muss dieses Zeichen ebenfalls als Hexadezimalcode
  geschrieben werden. Das betrifft beispielsweise:

  - `Schließen`, weil nach dem Code für 'ß' ein `e` folgt,
  - `Zurück`, weil nach dem Code für `ü` ein `c` folgt.

- Eingebundene Header-Dateien

  - Die Groß- und Kleinschreibung eingebundener Header-Dateien muss exakt stimmen.
  - In Pfaden müssen Schrägstriche (`/`) statt umgekehrter Schrägstriche (`\`)
    verwendet werden, damit der Code unter Linux kompatibel ist.

        @include <Objects/gViewCC.goh>

- Gleitkommazahlen

  - Der Datentyp `long double` (10 byte) wird nicht mehr unterstützt. Für Berechnungen können die folgenden Datentypen verwendet werden:

    - `double`: 8 Byte (IEEE64), ungefähr 12 Nachkommastellen,
    - `float`: 4 Byte (IEEE32).

  - Die Definition der `Float~`-Routinen, die direkt mit dem Floating-Point-Stack (FPStack) arbeiten,
    musste geändert werden. Statt eines Pointers auf eine
    `long double` Varibale (10 Bytes) erwarten sie jetzt einen Pointer auf eine `FloatNum` Struktur (8 Bytes). Alle Codesequenzen, die `Float~` Routinen verwenden, müssen angepasst werden.

    Zur Konvertierung stehen unter anderem die folgenden Routinen zur Verfügung. Ihre Definition und weitere
    Routinen finden Sie in der Datei `CInclude/math.h`.

        FloatIEEE64ToGeos80()   /* double ==> FPStack */
        FloatIEEE32ToGeos80()   /* float ==> FPStack */
        FloatDwordToFloat()     /* signed dword ==> FPStack */
        FloatWordToFloat()      /* signed word ==> FPStack */
        FloatPopNumber()        /* FPStack ==> FloatNum Struktur */

        FloatPushNumber()       /* FloatNum Strutur ==> FPStack */
        FloatGeos80ToIEEE64()   /* FPStack ==> double */
        FloatGeos80ToIEEE32()   /* FPStack ==> float */
        FloatToDword()          /* FPStack ==> signed dword or signed word */

- Inline Assembler

  Bei Assembler-Definitionen darf kein Semikolon am Ende stehen:

        #define PUSHDS __asm push ds /* push ds */

- Hinweise und Empfehlungen

  - Rücken Sie Textblöcke um 4 Leerzeichen ein. Verwenden Sie eine Tabulator-Schrittweite von 8.
  - Funktionsklammerpaare sollten in neuen Zeilen stehen.
  - Innerhalb von Funktionen bleibt die öffnende Klammer des Blocks in derselben Zeile.
  - Verwenden Sie CamelCase für Funktionsnamen.
  - Verwenden Sie für Kommentare ausschließlich `/**/`.
  - Verwenden Sie möglichst "sprechende" Variablen- und Funktionsnamen.
  - Halten Sie sich an den C89 Standard.
  
        void DemoFunc(int value) 
        {
            if ( value >= 0 ) {
                MessageBox("positive or zero"); /* zero is not positive */
            } else {
                MessageBox("negative");
            }
        }

  - Bevorzugen Sie MemAlloc() vor malloc(). Verwenden Sie malloc() ausschließlich für kleine, nur kurzzeitig benötige Speicherbereiche.
  - Vermeiden Sie `float` und `double` Brechnungen aus Performance Gründen. Verwenden Sie Integer-Oprationen,
    `WWFixed` oder die `Float~`-Routinen.
  
## 5 LDF-Dateien eigener Libraries

Die LDF-Dateien eigener Libraries müssen **nicht** in das Original-Repository
kopiert werden. Sie gehören in das Verzeichnis `LOCAL_ROOT/Include`. `pmake full` erledigt dies automatisch.


## 6. Übersetzungsdatei bei der Umstellung auf Englisch

Geoden sollten im PC/GEOS Repository in der englischen Version vorliegen. Wenn das zu migrierende Programm
in einer anderen Sprache, z.B. in Deutsch, vorliegt, sollte alle Texte übersetzt werden. Falls bereits eine
Übersetzungsdatei (im Beispiel von Deutsch nach Englisch) vorliegt, kann diese benutzt werden. Das Vorgehen
unter Verwendung des ResEdit Tools ist hier beschrieben. Nach jedem Schritt sollten Sie die Dateien speichern.

1. Die aktuelle Übersetzung (von Deutsch nach Englisch) exportieren, damit die
   englischen und deutschen Texte gesichert sind. Menüpunkt: `Export ASCII Translation File`

2. Eine neue Übersetzungsdatei der Geode anlegen.
   - Compilieren mit `pmake full`. Dadruch wird das Tool `loc`, dass die erfoderliche `.vm`-Datei
     anlegt, automatisch gerufen
   - Kopieren der NC-Geode und der `.vm`-Datei ins Source-Directory von ResEdit.
   - Mit ResEdit eine neue Übersetzungsdatei der Geode anlegen.
   Die deutschen Texte stehen jetzt zunächst links und rechts.

3. Eine Sicherheitskopie beider Übersetzungsdateien erstellen. In der Hoffnung, dass wir sie nicht benötigen.

4. Alle Chunks in der neuen Übersetzungsdatei modifizieren. Dazu beispielsweise ein
   Leerzeichen oder einen Zeilenumbruch einfügen und anschließend wieder
   entfernen. Andernfalls wird beim Update (Schritt 6) auch der deutsche Text auf der rechten Seite
   durch die englische Version ersetzt.

5. Die deutschen Texte im Code durch schrittweise die englischen Texte aus Schritt 1
   ersetzen. Zwischendurch das Programm immer wieder compilieren, um Probleme frühzeitig
   zu lokalisieren.

   In der im Schritt 1 exportierten Datei liegen die Platzhalter in der Form `@1` vor. Sie bei
   der Übernahme in den Code ersetzt werden:

         @1 → \01
         @2 → \02

**TEST  MICH**
   Aktuell dürfen Texte die Platzhalter `\01` und `\02` jeweils nur einmal
   enthalten. Eine zweifache Verwendung von `\01` funktioniert nicht.

6. Nach jedem Schritt die Übersetzungsdatei aktualisieren.
   - Compilieren mit `pmake full` und Kopieren der NC-Geode und der `.vm`-Datei wie in Schritt 2.
   - In ResEdit die Übersetungsdatei aktualisieren: Menü Datei -> Update -> Update Translation File.
   Aufgrund der
   Änderungen aus Schritt 4 sollten jetzt links die englischen Texte stehen, während die
   deutschen Texte auf der rechten Seite erhalten bleiben.


## 7 Ungewöhnliche Fehlermeldungen und ihre wahren Ursachen

     Error D:/G6/PCGEOS/Appl/IconEd/UI/appui.goc 8842: Illegal SJIS character 0x806e

**Ursache:** In einem Text (i.A. einem VisMoniker) wurde ein Nicht-ASCII-Ziechne (Bit 7 gesetzt) verwendet. 

**LÖsung:** Das Zeichen muss als hexadezimaler Code in den Text eingefügt werden.

### Fehler in `graphics.h`

      D:\G6\PCGEOS\CInclude\graphics.h(992): Error! E1009:      Expecting , but found 1
      D:\G6\PCGEOS\CInclude\graphics.h(992): Error! E1127:      Type required in parameter list

**Ursache:** `XCOMPFLAGS -dc` wurde in `local.mk` nicht entfernt.

### Speicherfehler bei `nclean`

**NACHSTELLEN _ NCLEAN ist nicht system**

      nclean: The memory could not be read. Exception fielded by 0x0040a0f0

Anschließend folgt ein Stack-Dump.

**Ursache:** `XCOMPFLAGS -d` wurde in `local.mk` nicht auskommentiert.

### Assertion in `RenameFileSrcMapEntry`

      Assertion Failed: FALSE, function RenameFileSrcMapEntry, file D:\G6\PCGEOS\Tools\glue\main.c, line 271.

**Ursache:** Eine Datei endet nicht mit einer Leerzeile beziehungsweise einem
abschließenden Zeilenumbruch.

### Ungültiges Objektmodul

     Error MUSIC.obj: invalid object module (not VM or MS format)
     Error PROCESS.eobj: invalid object module (not VM or MS format)

**Ursache:** Die Dateiendungen (.goc, .goh) wurden nicht kleingeschrieben.

### Fehler bei `const` und dem Flag `-zc`

**CHEK ME**

      Error mAppl.eobj:
      non-data FIXUPP record may only contain THREAD definitions

Bei Verwendung des Flags `-zc` können Konstrukte der folgenden Form unter
Umständen nicht kompiliert werden:

      static const GenAppUsabilityTuple * const vfar usabilityTable[] = {
          DesignModeList,
          GraphicsLayerList,
          ...
      };

      static const GenAppUsabilityTuple vfar GraphicsLayerList[] = {
          ...
      };

Ein `const` muss entfernt werden:

      static const GenAppUsabilityTuple * vfar usabilityTable[] = {
          ...
      };

      static GenAppUsabilityTuple vfar GraphicsLayerList[] = {
          ...
      };

### Assertion Failed in `GeoWrite`

      Assertion Failed: ssd->nodata || ssd->roff == sd->foff + ((int)(sd->size+15) & (int)~15) + (nrel + ssd->nrel) * fileOps->rtrelsize,
      function GeoWrite, file D:\G6\PCGEOS\Tools\glue\geo.c, line 1881.

      ABNORMAL TERMINATION

**Ursache:** Es gibt eine leere Datenressource.

**Lösung:** Der leeren Ressource einen Dummy-Chunk hinzufügen.

### Erforderliche Libraries nicht gefunden

      Error sprite.gp 60:
      Cant find required library geos in any of the platform files

      Error sprite.gp 60:
      Cant find required library ansic in any of the platform files

**Ursache:** Eine Library wurde als `exempt` angegeben.

**Lösung:** In diesem Fall muss ein `platform`-Statement verwendet werden.

### Expecting constant but found ppnumber

      Document/database.goc(326): Error! E1149: Expecting constant but found ppnumber

**Ursache:** In einem EC-Makro fehlt eine schließende Klammer `)`.

