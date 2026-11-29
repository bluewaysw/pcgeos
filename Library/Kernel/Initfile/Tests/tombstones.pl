#!/usr/bin/perl
# Host-side INI contract fixtures. Does not execute the GEOS assembly.
# Run: perl Library/Kernel/Initfile/Tests/tombstones.pl
use strict;
use warnings;

my $checks = 0;
sub Check {
    my ($ok, $name) = @_;
    die "FAIL: $name\n" unless $ok;
    ++$checks;
}

sub Deleted {
    return $_[0] =~ /\A[ \t]*\@deleted[ \t]*(?:;[^\r\n\x1a\0]*)?(?:[\r\n\x1a\0]|\z)/;
}

# Each hash is one INI layer, in priority order; values retain raw syntax.
sub ReadValues {
    my ($layers, $key, $first, $all) = @_;
    my @values;
    for my $i (0 .. ($first ? 0 : $#$layers)) {
        next unless exists $layers->[$i]{$key};
        my $raw = $layers->[$i]{$key};
        last if Deleted($raw);
        push @values, $raw;
        last unless $all;
    }
    return @values;
}

sub DeleteKey {
    my ($layers, $key) = @_;
    return if exists $layers->[0]{$key} && Deleted($layers->[0]{$key});
    my @lower = @$layers[1 .. $#$layers];
    if (@lower && ReadValues(\@lower, $key, 0, 0)) {
        $layers->[0]{$key} = '@deleted';
    } else {
        delete $layers->[0]{$key};
    }
}

sub WriteString {
    my ($layers, $key, $value) = @_;
    $layers->[0]{$key} = ($value eq '' || Deleted($value)) ? "{$value}" : $value;
}

sub ReadTyped {
    my ($layers, $key, $type, $default) = @_;
    my @raw = ReadValues($layers, $key, 0, 0);
    return (1, $default) unless @raw;
    my $value = $raw[0];
    $value =~ s/\A\{(.*)\}\z/$1/s;
    $value = ($value eq 'true' ? 1 : 0) if $type eq 'boolean';
    return (0, $value);
}

for my $raw ('@deleted', " \t\@deleted\t ", '@deleted; note',
             "\@deleted \t; note\r\nnext = true", "\@deleted\r\n",
             "\@deleted\n", "\@deleted\x1a", "\@deleted\0") {
    Check(Deleted($raw), 'complete bare marker');
}
for my $raw ('', '{}', '@Deleted', '@DELETED', '@deletedLater',
             '@deleted later', '@ deleted', '{@deleted}',
             "{\r\n\@deleted\r\n}", ';@deleted', '\@deleted') {
    Check(!Deleted($raw), 'ordinary data is not a marker');
}
for my $end (0 .. 7) {
    Check(!Deleted(substr('@deleted', 0, $end)), 'truncated marker');
}

for my $type ('string', 'data', 'integer', 'boolean') {
    my %values = (string => 'factory', data => '4142',
                  integer => '42', boolean => 'true');
    my $layers = [{}, {value => $values{$type}}];
    DeleteKey($layers, 'value');
    Check($layers->[0]{value} eq '@deleted', "$type inherited deletion");
    my ($error, $output) = ReadTyped($layers, 'value', $type, 'unchanged');
    Check($error && $output eq 'unchanged', "$type missing preserves output");
    Check(!ReadValues($layers, 'value', 1, 0), "$type primary-only missing");
    Check(!ReadValues($layers, 'value', 0, 1), "$type read-all missing");
    $layers->[1] = {};
    DeleteKey($layers, 'value');
    Check($layers->[0]{value} eq '@deleted', 'retain marker without lower key');
    $layers->[1]{value} = 'new factory';
    Check(!ReadValues($layers, 'value', 0, 0), 'retain marker across factory update');
    $layers->[0]{value} = $values{$type};
    Check(ReadValues($layers, 'value', 0, 0) == 1, "$type replacement write");
}

for my $raw ('0', 'false', '{}') {
    my $layers = [{}, {value => $raw}];
    DeleteKey($layers, 'value');
    Check($layers->[0]{value} eq '@deleted', 'lower empty, zero and false keys exist');
}
my $future = [{value => 'local'}, {}];
DeleteKey($future, 'value');
$future->[1]{value} = 'new factory';
Check((ReadValues($future, 'value', 0, 0))[0] eq 'new factory',
      'new factory key appears after a local-only deletion');

my $layers = [{value => 'local'}, {value => 'factory'}];
DeleteKey($layers, 'value');
Check($layers->[0]{value} eq '@deleted', 'local override deletion');
DeleteKey($layers, 'value');
Check($layers->[0]{value} eq '@deleted', 'repeated deletion');
my $saved = [{%{$layers->[0]}}, {%{$layers->[1]}}];
Check(!ReadValues($saved, 'value', 0, 0), 'saved marker survives reload');
delete $saved->[0]{value};
Check((ReadValues($saved, 'value', 0, 0))[0] eq 'factory', 'manual inheritance reset');

for my $layers ([{value => 'local'}], [{value => 'local'}, {}], [{}, {}]) {
    DeleteKey($layers, 'value');
    Check(!exists $layers->[0]{value}, 'no lower value means physical deletion');
}
$layers = [{value => 'local'}, {value => '@deleted'}, {value => 'factory'}];
DeleteKey($layers, 'value');
Check(!exists $layers->[0]{value}, 'lower barrier means no effective factory value');
Check(!ReadValues($layers, 'value', 0, 0), 'lower barrier blocks third layer');
$layers->[0]{value} = 'local';
Check(join(',', ReadValues($layers, 'value', 0, 1)) eq 'local',
      'read-all keeps contributions before a barrier');
$layers = [{value => 'local'}, {}, {value => 'factory'}];
DeleteKey($layers, 'value');
Check($layers->[0]{value} eq '@deleted', 'find lower key across missing layer');

$layers = [{}, {value => 'factory'}];
WriteString($layers, 'value', '@deleted');
Check($layers->[0]{value} eq '{@deleted}', 'literal marker is enclosed');
Check((ReadTyped($layers, 'value', 'string', 'default'))[1] eq '@deleted',
      'literal marker round trip');
WriteString($layers, 'value', '');
Check((ReadTyped($layers, 'value', 'string', 'default'))[1] eq '', 'empty string');
DeleteKey($layers, 'value');
Check($layers->[0]{value} eq '@deleted', 'empty local value still masks a factory key');

# List fixtures retain the existing exact-entry sidecar and rewrite snapshot.
# Entries compare as token streams: spacing does not matter.
sub Norm { (my $x = shift) =~ s/\s+//g; return $x }

# key.list is a scalar: the first file with a value decides. Keys
# without it behave as before layered lists. The checks up to the
# "Marked and unmarked lists" section model a key marked merged.
our $defaultClass = 'merged';
sub ListClass {
    my ($layers, $key) = @_;
    my ($class) = ReadValues($layers, "$key.list", 0, 0);
    $class = $defaultClass unless defined $class;
    $class = lc $class;
    return $class eq 'merged' || $class eq 'local-first' ? $class : '';
}

sub ReadList {
    my ($layers, $key) = @_;
    $key = 'items' unless defined $key;
    my $class = ListClass($layers, $key);
    unless ($class) {
        # Unmarked: the list of the first file with the key.
        my ($raw) = ReadValues($layers, $key, 0, 0);
        return defined $raw ? split(/,/, $raw) : ();
    }
    return () if exists $layers->[0]{$key} && Deleted($layers->[0]{$key});
    my %disabled = map {Norm($_) => 1} split /,/, ($layers->[0]{"$key.disabled"} || '');
    my %seen;
    my @lower = @$layers[1 .. $#$layers];
    my @factory = grep {!$disabled{Norm($_)}}
                  map {split /,/} ReadValues(\@lower, $key, 0, 1);
    my @local = map {split /,/} ReadValues($layers, $key, 1, 0);
    return grep {!$seen{Norm($_)}++} (@local, @factory)
        if $class eq 'local-first' && @local;
    return grep {!$seen{Norm($_)}++} (@factory, @local);
}

$layers = [{'items.disabled' => 'A'}, {items => 'A,B'}];
my @lower = @$layers[1 .. $#$layers];
my @snapshot = split /,/, (ReadValues(\@lower, 'items', 0, 0))[0];
DeleteKey($layers, 'items');
Check(!ReadList($layers), 'whole-list marker blocks merging');
Check(join(',', @snapshot) eq 'A,B', 'snapshot reads below primary marker');
$layers->[0]{'items.disabled'} = join(',', @snapshot);
Check(!ReadList($layers), 'commit snapshot does not remove whole-key marker');
# First append restores B by matching the factory snapshot, with no local write.
delete $layers->[0]{items};
@snapshot = grep {$_ ne 'B'} @snapshot;
$layers->[0]{'items.disabled'} = join(',', @snapshot);
Check(!exists $layers->[0]{items}, 'factory-match optimization skips local write');
Check(join(',', ReadList($layers)) eq 'B', 'rewrite clears whole-key marker');
Check($layers->[0]{'items.disabled'} eq 'A', 'existing disabled item stays disabled');
$layers->[0]{items} = 'C';
Check(join(',', ReadList($layers)) eq 'B,C', 'local list item merges normally');
$layers->[1]{items} = 'A,B,D';
Check(join(',', ReadList($layers)) eq 'B,D,C', 'new factory list item remains visible');

# Operation fixtures model a pending rewrite of one known list key.
# Snapshots and layer hashes are separate, as they are in the kernel.
sub PublishRewrite {
    my ($state) = @_;
    return unless exists $state->{snapshot};
    my $key = "$state->{key}.disabled";
    if (@{$state->{snapshot}}) {
        $state->{layers}[0]{$key} = join(',', @{$state->{snapshot}});
    } else {
        delete $state->{layers}[0]{$key};
    }
}

sub FinishRewrite {
    my ($state) = @_;
    PublishRewrite($state);
    delete $state->{snapshot};
    delete $state->{key};
}

sub BeginRewrite {
    my ($state, $key) = @_;
    FinishRewrite($state);
    DeleteKey($state->{layers}, $key);
    my @lower = @{$state->{layers}}[1 .. $#{$state->{layers}}];
    # One factory view: all lower layers up to a marker.
    my @raw = ReadValues(\@lower, $key, 0, 1);
    if (@raw) {
        $state->{key} = $key;
        $state->{snapshot} = [map {split /,/} @raw];
    }
}

sub AppendSection {
    my ($state, $key, $entry) = @_;
    FinishRewrite($state) if exists $state->{key} && $state->{key} ne $key;
    my $primary = $state->{layers}[0];
    delete $primary->{$key} if exists $primary->{$key} && Deleted($primary->{$key});
    my $skip = 0;
    if (exists $state->{snapshot}) {
        my @left = grep {$_ ne $entry} @{$state->{snapshot}};
        $skip = @left != @{$state->{snapshot}};
        $state->{snapshot} = \@left;
    }
    unless ($skip) {
        my @disabled = split /,/, ($primary->{"$key.disabled"} || '');
        my @left = grep {$_ ne $entry} @disabled;
        if (@left != @disabled) {
            if (@left) {
                $primary->{"$key.disabled"} = join(',', @left);
            } else {
                delete $primary->{"$key.disabled"};
            }
        } else {
            $primary->{$key} = join(',', grep {length} ($primary->{$key} || '', $entry));
        }
    }
    PublishRewrite($state);
}

sub DeleteSection {
    my ($state, $key, $index) = @_;
    FinishRewrite($state);
    my @list = ReadList($state->{layers}, $key);
    return if $index > $#list;
    my $entry = $list[$index];
    my @lower = @{$state->{layers}}[1 .. $#{$state->{layers}}];
    my $primary = $state->{layers}[0];
    # Active factory entry: in the factory view and not yet disabled.
    my %disabled = map {$_ => 1} split /,/, ($primary->{"$key.disabled"} || '');
    my @factory = grep {!$disabled{$_}}
                  map {split /,/} ReadValues(\@lower, $key, 0, 1);
    if (grep {$_ eq $entry} @factory) {
        $primary->{"$key.disabled"} = join(',',
            grep {length} ($primary->{"$key.disabled"} || '', $entry));
    } else {
        $primary->{$key} = join(',', grep {$_ ne $entry}
            split /,/, ($primary->{$key} || ''));
    }
}

sub SavePrimary {
    my ($state) = @_;
    FinishRewrite($state);
    return {%{$state->{layers}[0]}};
}

sub RemoveCategory {
    my ($state, $category) = @_;
    FinishRewrite($state);
    for my $key (keys %{$state->{layers}[0]}) {
        delete $state->{layers}[0]{$key} if index($key, "$category/") == 0;
    }
}

sub RestorePrimary {
    my ($state, $backup, $failure) = @_;
    # A failed staging step has no effect on the active state.
    return 1 if $failure;
    $state->{layers}[0] = {%$backup};
    delete $state->{snapshot};
    delete $state->{key};
    delete $state->{cache};
    if (exists $state->{hash}) {
        my %keys;
        $keys{$_} = 1 for map {keys %$_} @{$state->{layers}};
        $state->{hash} = [sort keys %keys];
    }
    return 0;
}

my $state = {layers => [{}, {items => 'A,B,C'}]};
BeginRewrite($state, 'items');
AppendSection($state, 'items', 'A');
Check(join(',', ReadList($state->{layers})) eq 'A', 'partial rewrite visible before commit');
Check(!exists $state->{layers}[0]{items}, 'factory match skips the local write');
Check(join(',', @{$state->{snapshot}}) eq 'B,C', 'snapshot retained after publication');
AppendSection($state, 'items', 'B');
Check(join(',', ReadList($state->{layers})) eq 'A,B', 'next factory item can still match');
AppendSection($state, 'items', 'D');
Check(join(',', ReadList($state->{layers})) eq 'A,B,D', 'local write publishes exclusions too');
FinishRewrite($state);
Check(join(',', ReadList($state->{layers})) eq 'A,B,D', 'commit preserves visible rewrite');

$state = {layers => [{'items.disabled' => 'A'}, {items => 'A,B'}]};
BeginRewrite($state, 'items');
AppendSection($state, 'items', 'B');
Check(join(',', ReadList($state->{layers})) eq 'B', 'existing disabled entry retained before commit');
AppendSection($state, 'items', 'A');
Check(!exists $state->{layers}[0]{'items.disabled'}, 'complete rewrite clears empty exclusion sidecar');
Check(join(',', ReadList($state->{layers})) eq 'A,B', 'rewritten disabled factory item restored');

$state = {layers => [{}, {items => 'A,B,C'}]};
BeginRewrite($state, 'items');
AppendSection($state, 'items', 'A');
AppendSection($state, 'items', 'B');
DeleteSection($state, 'items', 0);
Check(join(',', ReadList($state->{layers})) eq 'B', 'item index uses current rewritten list');
FinishRewrite($state);
Check(join(',', ReadList($state->{layers})) eq 'B', 'commit cannot undo item deletion');

BeginRewrite($state, 'items');
AppendSection($state, 'items', 'B');
my $backup = SavePrimary($state);
Check(!exists $state->{snapshot}, 'save finishes pending rewrite');
$state->{layers}[0] = {};
Check(!RestorePrimary($state, $backup, ''), 'restore saved primary');
Check(join(',', ReadList($state->{layers})) eq 'B', 'backup includes pending exclusions');

for my $category ('devices', 'other') {
    $state = {layers => [{'other/key' => 'local'}, {'devices/items' => 'A,B'}]};
    BeginRewrite($state, 'devices/items');
    AppendSection($state, 'devices/items', 'A');
    RemoveCategory($state, $category);
    FinishRewrite($state);
    Check(!grep({index($_, "$category/") == 0} keys %{$state->{layers}[0]}),
          'deleted category stays physically absent after commit');
    if ($category eq 'devices') {
        Check(join(',', ReadList($state->{layers}, 'devices/items')) eq 'A,B',
              'physical category deletion restores factory inheritance');
    } else {
        Check(join(',', ReadList($state->{layers}, 'devices/items')) eq 'A',
              'other category deletion preserves pending list changes');
    }
}

for my $failure ('open', 'size', 'allocation', 'read', 'short read', 'EOF', 'validation') {
    $state = {layers => [{}, {items => 'A,B'}], cache => 123, hash => ['old']};
    BeginRewrite($state, 'items');
    AppendSection($state, 'items', 'A');
    Check(RestorePrimary($state, {}, $failure), "$failure failure reports an error");
    Check(join(',', ReadList($state->{layers})) eq 'A' && $state->{cache} == 123
          && $state->{hash}[0] eq 'old' && join(',', @{$state->{snapshot}}) eq 'B',
          "$failure failure keeps buffer, pending state and cache");
    AppendSection($state, 'items', 'B');
    Check(join(',', ReadList($state->{layers})) eq 'A,B',
          "$failure failure allows rewrite to continue");
}

$state = {layers => [{}, {items => 'A,B', lower => 'unchanged'}],
          cache => 123, hash => ['old']};
BeginRewrite($state, 'items');
AppendSection($state, 'items', 'A');
Check(!RestorePrimary($state, {items => 'C'}, ''), 'successful restore installs backup');
Check(!exists $state->{snapshot} && !exists $state->{cache}, 'restore discards old snapshot and offsets');
Check(join(',', @{$state->{hash}}) eq 'items,lower', 'restore refreshes lookup model for all layers');
Check((ReadValues($state->{layers}, 'lower', 0, 0))[0] eq 'unchanged',
      'successful restore keeps lower buffers');
FinishRewrite($state);
Check($state->{layers}[0]{items} eq 'C' && !exists $state->{layers}[0]{'items.disabled'},
      'commit cannot apply the replaced buffer snapshot');

# --- Layered list contract -------------------------------------------------
# A list key is present if the primary has a (non-marker) value or the
# factory view has one. A present list can have zero entries.
sub ListExists {
    my ($layers, $key) = @_;
    my $primary = $layers->[0];
    return 0 if exists $primary->{$key} && Deleted($primary->{$key});
    return 1 if exists $primary->{$key};
    my @lower = @$layers[1 .. $#$layers];
    return scalar ReadValues(\@lower, $key, 0, 1);
}

sub DeleteByValue {
    my ($state, $key, $entry) = @_;
    my $deleted = 0;
    for my $try (0 .. $#{$state->{layers}} + 1) {
        my @list = ReadList($state->{layers}, $key);
        my ($index) = grep {$list[$_] eq $entry} 0 .. $#list;
        last unless defined $index;
        DeleteSection($state, $key, $index);
        ++$deleted;
    }
    return $deleted;
}

sub ReplaceList {
    my ($state, $key, @entries) = @_;
    FinishRewrite($state);
    my $primary = $state->{layers}[0];
    my @lower = @{$state->{layers}}[1 .. $#{$state->{layers}}];
    my @factory = map {split /,/} ReadValues(\@lower, $key, 0, 1);
    unless (@entries) {
        if (@factory) {
            $primary->{"$key.disabled"} = join(',', @factory);
            delete $primary->{$key};
        } else {
            $primary->{$key} = '';
            delete $primary->{"$key.disabled"};
        }
        return;
    }
    BeginRewrite($state, $key);
    AppendSection($state, $key, $_) for @entries;
    FinishRewrite($state);
}

sub ResetList {
    my ($state, $key) = @_;
    FinishRewrite($state);
    delete $state->{layers}[0]{$key};
    delete $state->{layers}[0]{"$key.disabled"};
}

# All lower layers form one factory view.
$state = {layers => [{}, {items => 'A'}, {items => 'B'}]};
Check(join(',', ReadList($state->{layers})) eq 'A,B', 'factory view merges all lower layers');
DeleteSection($state, 'items', 1);
Check(join(',', ReadList($state->{layers})) eq 'A', 'delete by index reaches the third layer');
Check($state->{layers}[0]{'items.disabled'} eq 'B', 'third-layer entry recorded as disabled');
$state = {layers => [{}, {items => 'A'}, {items => 'B'}]};
BeginRewrite($state, 'items');
AppendSection($state, 'items', 'B');
FinishRewrite($state);
Check(join(',', ReadList($state->{layers})) eq 'B', 'rewrite snapshot covers all lower layers');
Check(!exists $state->{layers}[0]{items}, 'third-layer factory entry stays a factory entry');
$state = {layers => [{}, {items => '@deleted'}, {items => 'B'}]};
Check(!ReadList($state->{layers}), 'lower marker ends the factory view');

# Delete by value: no index, both copies of a legacy local duplicate go.
$state = {layers => [{items => 'A,C'}, {items => 'A,B'}]};
Check(join(',', ReadList($state->{layers})) eq 'A,B,C', 'legacy local copy is merged once');
Check(DeleteByValue($state, 'items', 'A') == 2, 'factory entry and local copy deleted');
Check(join(',', ReadList($state->{layers})) eq 'B,C', 'deleted entry stays hidden');
Check(!DeleteByValue($state, 'items', 'X'), 'no match reports failure');
Check(DeleteByValue($state, 'items', 'C') == 1, 'local entry deleted');
Check(join(',', ReadList($state->{layers})) eq 'B', 'local entry removed physically');

# Replace keeps factory entries as factory entries.
$state = {layers => [{}, {items => 'A,B,C'}]};
ReplaceList($state, 'items', 'C', 'A', 'D');
Check(join(',', ReadList($state->{layers})) eq 'A,C,D', 'replace: factory order first, then local');
Check($state->{layers}[0]{'items.disabled'} eq 'B', 'replace disables unpassed factory entries');
Check($state->{layers}[0]{items} eq 'D', 'replace stores only new entries locally');
$state->{layers}[1]{items} = 'A,B,C,E';
Check(join(',', ReadList($state->{layers})) eq 'A,C,E,D', 'later factory additions still appear');

# Explicitly empty lists are present, unlike deleted keys.
$state = {layers => [{}, {items => 'A,B'}]};
ReplaceList($state, 'items');
Check(!ReadList($state->{layers}) && ListExists($state->{layers}, 'items'),
      'empty replace with factory list: present, no entries');
DeleteKey($state->{layers}, 'items');
Check(!ListExists($state->{layers}, 'items'), 'deleted key reads as missing');
$state = {layers => [{'items.disabled' => 'Z'}]};
ReplaceList($state, 'items');
Check(!ReadList($state->{layers}) && ListExists($state->{layers}, 'items')
      && !exists $state->{layers}[0]{'items.disabled'},
      'empty replace without factory list: empty value, stale sidecar dropped');
$state = {layers => [{}, {items => 'A,B'}]};
ReplaceList($state, 'items');
ReplaceList($state, 'items', 'B');
Check(join(',', ReadList($state->{layers})) eq 'B', 'replace after empty restores factory entry');

# Reset returns to the factory list.
$state = {layers => [{items => 'D', 'items.disabled' => 'A'}, {items => 'A,B'}]};
ResetList($state, 'items');
Check(join(',', ReadList($state->{layers})) eq 'A,B', 'reset restores the factory list');
$state = {layers => [{items => '@deleted'}, {items => 'A'}]};
ResetList($state, 'items');
Check(join(',', ReadList($state->{layers})) eq 'A', 'reset removes a whole-key marker');

# Ordered lists: key.order = local puts local entries first.
$state = {layers => [{items => 'X'}, {items => 'A,*', 'items.list' => 'local-first'}]};
Check(join(',', ReadList($state->{layers})) eq 'X,A,*', 'factory-declared order: local entry before catch-all');
$state->{layers}[0]{'items.list'} = 'merged';
Check(join(',', ReadList($state->{layers})) eq 'A,*,X', 'primary order overrides factory order');
$state = {layers => [{items => 'A,X', 'items.disabled' => '*', 'items.list' => 'LOCAL-FIRST'}, {items => 'A,*'}]};
Check(join(',', ReadList($state->{layers})) eq 'A,X', 'local-first keeps exclusions and drops duplicates');
$state = {layers => [{}, {items => 'A,B', 'items.list' => 'local-first'}]};
Check(join(',', ReadList($state->{layers})) eq 'A,B', 'local-first without local entries is the factory list');
$state = {layers => [{items => 'X'}, {items => 'A,B', 'items.list' => 'local-first'}]};
DeleteSection($state, 'items', 1);
Check(join(',', ReadList($state->{layers})) eq 'X,B', 'index follows the local-first order');
$state = {layers => [{items => 'X', 'items.list' => 'local-first'}, {items => 'A'}]};
ResetList($state, 'items');
Check(join(',', ReadList($state->{layers})) eq 'A' && $state->{layers}[0]{'items.list'} eq 'local-first',
      'reset drops local entries and keeps the list class');

# --- Marked and unmarked lists, plain routines ------------------------------
# InitFileReadString/WriteString/DeleteEntry/DeleteStringSection as the
# kernel maps them: list semantics for marked keys, old behavior otherwise.
sub PlainRead {
    my ($layers, $key) = @_;
    return join(',', ReadList($layers, $key)) if ListClass($layers, $key);
    my ($raw) = ReadValues($layers, $key, 0, 0);
    return $raw;
}
sub PlainWrite {
    my ($state, $key, $text) = @_;
    return ReplaceList($state, $key, grep {length} split /,/, $text)
        if ListClass($state->{layers}, $key);
    $state->{layers}[0]{$key} = $text;
}
sub PlainDeleteEntry {
    my ($state, $key) = @_;
    return ResetList($state, $key) if ListClass($state->{layers}, $key);
    DeleteKey($state->{layers}, $key);
}
sub PlainAppend {
    my ($state, $key, $entry) = @_;
    return AppendSection($state, $key, $entry) if ListClass($state->{layers}, $key);
    my $primary = $state->{layers}[0];
    unless (exists $primary->{$key} && !Deleted($primary->{$key})) {
        # Copy-on-write: keep the lower list visible.
        my ($raw) = ReadValues($state->{layers}, $key, 0, 0);
        $primary->{$key} = $raw if defined $raw;
    }
    $primary->{$key} = join(',', grep {length} ($primary->{$key} || '', $entry));
}
sub PlainDeleteSection {
    my ($state, $key, $index) = @_;
    if (ListClass($state->{layers}, $key)) {
        my @list = ReadList($state->{layers}, $key);
        return 0 unless defined $list[$index];
        my $entry = $list[$index];
        my $n = 0;
        for my $try (0 .. $#{$state->{layers}} + 1) {
            my @now = ReadList($state->{layers}, $key);
            my ($i) = grep {Norm($now[$_]) eq Norm($entry)} 0 .. $#now;
            last unless defined $i;
            DeleteSection($state, $key, $i);
            ++$n;
        }
        return $n;
    }
    my @list = ReadList($state->{layers}, $key);
    splice @list, $index, 1;
    $state->{layers}[0]{$key} = join(',', @list);
    return 1;
}

$defaultClass = '';
# Unmarked: first file wins, positions stay, duplicates stay.
$state = {layers => [{}, {items => 'A,B,A', 'items.disabled' => 'B'}]};
Check(join(',', ReadList($state->{layers})) eq 'A,B,A', 'unmarked list: first file, duplicates kept');
$state->{layers}[0]{'items.disabled'} = 'A';
Check(join(',', ReadList($state->{layers})) eq 'A,B,A', 'unmarked list ignores key.disabled');
$state->{layers}[0]{items} = 'X';
Check(join(',', ReadList($state->{layers})) eq 'X', 'unmarked list: local list replaces lower list');
$state = {layers => [{}, {items => 'A,B'}]};
PlainAppend($state, 'items', 'C');
Check(join(',', ReadList($state->{layers})) eq 'A,B,C', 'unmarked append copies the lower list first');
$state = {layers => [{}, {items => 'A,B,C'}]};
PlainDeleteSection($state, 'items', 1);
Check($state->{layers}[0]{items} eq 'A,C' && join(',', ReadList($state->{layers})) eq 'A,C',
      'unmarked delete copies the list without the entry');
$state = {layers => [{}, {items => 'A,B'}]};
PlainWrite($state, 'items', 'B');
Check(join(',', ReadList($state->{layers})) eq 'B' && !exists $state->{layers}[0]{'items.disabled'},
      'unmarked plain write stores the whole list locally');
Check(PlainRead($state->{layers}, 'items') eq 'B', 'unmarked plain read: first file');

# Marked: plain routines follow the list contract.
$state = {layers => [{}, {items => 'A,B,C', 'items.list' => 'merged'}]};
PlainWrite($state, 'items', 'C,A,D');
Check(join(',', ReadList($state->{layers})) eq 'A,C,D', 'marked plain write replaces the list');
Check($state->{layers}[0]{items} eq 'D' && $state->{layers}[0]{'items.disabled'} eq 'B',
      'marked plain write keeps factory entries as factory entries');
Check(PlainRead($state->{layers}, 'items') eq 'A,C,D', 'marked plain read returns the visible list');
PlainWrite($state, 'items', '');
Check(!ReadList($state->{layers}) && ListExists($state->{layers}, 'items'),
      'marked plain write of an empty string: present, no entries');
PlainDeleteEntry($state, 'items');
Check(join(',', ReadList($state->{layers})) eq 'A,B,C', 'marked delete entry returns to the factory list');
$state = {layers => [{items => 'D'}, {items => 'A', 'items.list' => 'merged'}]};
PlainWrite($state, 'items', 'A,D,E');
Check(join(',', ReadList($state->{layers})) eq 'A,D,E', 'marked single change keeps local order');

# One comparison rule: spacing variants are one entry.
$state = {layers => [{items => 'A=1'}, {items => 'A = 1,B', 'items.list' => 'merged'}]};
Check(join(',', ReadList($state->{layers})) eq 'A = 1,B', 'spacing variant of a factory entry appears once');
Check(PlainDeleteSection($state, 'items', 0) == 2, 'delete by index removes factory entry and local variant');
Check(join(',', ReadList($state->{layers})) eq 'B', 'no equivalent copy reappears');

# Lists marked in a lower file, class overridden in the primary file.
$state = {layers => [{items => 'X', 'items.list' => 'none'}, {items => 'A', 'items.list' => 'merged'}]};
Check(join(',', ReadList($state->{layers})) eq 'X', 'primary key.list can unmark a list');

print "PASS: $checks host-side contract checks (GEOS assembly not executed)\n";
