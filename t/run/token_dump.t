#!./perl

# Tests the output of PERL_DUMP_TOKENS, whose format is described in
# perltokens.pod.

BEGIN {
    chdir "t" if -d "t";
    require "./test.pl";
    set_up_inc("../lib");
}

use strict;
use warnings;

my $script = tempfile();
my $dump   = tempfile();

note "names";

tokens_are( <<'PERL', <<'TOKENS', "keywords, builtins and variables" );
my ($x, @y) = shift; print $#y if $y[0]
PERL
keyword my
punctuation (
variable $x
operator ,
variable @y
punctuation )
operator =
builtin shift
punctuation ;
builtin print
variable $#y
keyword if
variable $y
punctuation [
number 0
punctuation ]
TOKENS

tokens_are( <<'PERL', <<'TOKENS', "dereferences" );
@$x; %{$x}; $$x[0]; &$x; $x->@*; ${x}; @{+x}
PERL
operator @
variable $x
punctuation ;
operator %
punctuation {
variable $x
punctuation }
punctuation ;
operator $
variable $x
punctuation [
number 0
punctuation ]
punctuation ;
operator &
variable $x
punctuation ;
variable $x
operator ->
operator @*
punctuation ;
variable ${x}
punctuation ;
operator @
punctuation {
operator +
bareword x
punctuation }
TOKENS

tokens_are( <<'PERL', <<'TOKENS', "functions that are defined and called" );
sub foo ($;$) { return } foo(1); &foo; sort foo 2; sub bar; bar 3
PERL
keyword sub
sub-name foo
prototype ($;$)
punctuation {
keyword return
punctuation }
function foo
punctuation (
number 1
punctuation )
punctuation ;
function &foo
punctuation ;
builtin sort
function foo
number 2
punctuation ;
keyword sub
sub-name bar
punctuation ;
function bar
number 3
TOKENS

tokens_are( <<'PERL', <<'TOKENS', "constant functions with and without parentheses" );
use constant PI => 3; PI; PI( );
PERL
keyword use
package constant
quoted-word PI
operator =>
number 3
punctuation ;
function PI
punctuation ;
function PI
punctuation (
punctuation )
punctuation ;
TOKENS

tokens_are( <<'PERL', <<'TOKENS', "methods" );
Foo->bar; $x->Foo::baz(1); new Foo 2
PERL
package Foo
operator ->
method bar
punctuation ;
variable $x
operator ->
method Foo::baz
punctuation (
number 1
punctuation )
punctuation ;
method new
package Foo
number 2
TOKENS

tokens_are( <<'PERL', <<'TOKENS', "packages and versions" );
use 5.010; package Foo::Bar 1.2 { } my Foo::Bar $x = v1.2;
PERL
keyword use
version 5.010
punctuation ;
keyword package
package Foo::Bar
version 1.2
punctuation {
punctuation }
keyword my
package Foo::Bar
variable $x
operator =
version v1.2
punctuation ;
TOKENS

tokens_are( <<'PERL', <<'TOKENS', "words that are strings" );
$h{if}; $h{-x}; +{ y => 1, -s => 2, print
=> 3 }
PERL
variable $h
punctuation {
quoted-word if
punctuation }
punctuation ;
variable $h
punctuation {
operator -
quoted-word x
punctuation }
punctuation ;
operator +
punctuation {
quoted-word y
operator =>
number 1
operator ,
operator -
quoted-word s
operator =>
number 2
operator ,
quoted-word print
operator =>
number 3
punctuation }
TOKENS

tokens_are( <<'PERL', <<'TOKENS', "a word that looks like a version is a string before =>" );
+{ v65 => 1, v1.2 => 2, 3 => v66 }
PERL
operator +
punctuation {
quoted-word v65
operator =>
number 1
operator ,
version v1.2
operator =>
number 2
operator ,
number 3
operator =>
version v66
punctuation }
TOKENS

tokens_are( <<'PERL', <<'TOKENS', "labels" );
FOO : while (1) { next FOO }
PERL
label FOO
punctuation :
keyword while
punctuation (
number 1
punctuation )
punctuation {
keyword next
label FOO
punctuation }
TOKENS

tokens_are( <<'PERL', <<'TOKENS', "blocks and subs with special names" );
BEGIN { } sub END { } AUTOLOAD { }
PERL
keyword BEGIN
punctuation {
punctuation }
keyword sub
sub-name END
punctuation {
punctuation }
sub-name AUTOLOAD
punctuation {
punctuation }
TOKENS

tokens_are( <<'PERL', <<'TOKENS', "attributes" );
use attributes; sub foo : lvalue prototype($) { } my $x : shared;
PERL
keyword use
package attributes
punctuation ;
keyword sub
sub-name foo
punctuation :
attribute lvalue
attribute prototype
attribute-arguments ($)
punctuation {
punctuation }
keyword my
variable $x
punctuation :
attribute shared
punctuation ;
TOKENS

tokens_are( <<'PERL', <<'TOKENS', "signatures" );
use feature "signatures"; sub foo ($x, $, $y //= 1, @) { }
PERL
keyword use
package feature
string "signatures"
 content signatures
punctuation ;
keyword sub
sub-name foo
punctuation (
variable $x
operator ,
variable $
operator ,
variable $y
operator //=
number 1
operator ,
variable @
punctuation )
punctuation {
punctuation }
TOKENS

tokens_are( <<'PERL', <<'TOKENS', "file handles" );
open(FH, "<", $x); print FH 1; print {FH} 1; close FH; STDOUT->flush
PERL
builtin open
punctuation (
filehandle FH
operator ,
string "<"
 content <
operator ,
variable $x
punctuation )
punctuation ;
builtin print
filehandle FH
number 1
punctuation ;
builtin print
punctuation {
bareword FH
punctuation }
number 1
punctuation ;
builtin close
filehandle FH
punctuation ;
filehandle STDOUT
operator ->
method flush
TOKENS

note "quotes";

tokens_are( <<'PERL', <<'TOKENS', "variables in a string" );
"a $x[1] ${y}z @$z-"
PERL
string "a $x[1] ${y}z @$z-"
 content a $x[1] ${y}z @$z-
  variable $x
  punctuation [
  number 1
  punctuation ]
  variable ${y}
  operator @
  variable $z
TOKENS

tokens_are( <<'PERL', <<'TOKENS', "text after an element in curly brackets" );
"${foo[1]} tail ${h{k}} more"
PERL
string "${foo[1]} tail ${h{k}} more"
 content ${foo[1]} tail ${h{k}} more
  variable ${foo
  punctuation [
  number 1
  punctuation ]
  punctuation }
  variable ${h
  punctuation {
  quoted-word k
  punctuation }
  punctuation }
TOKENS

tokens_are( <<'PERL', <<'TOKENS', "nested quotes" );
qq{a @{[ foo("$y") ]} \U$z->{b}\E-}
PERL
string qq{a @{[ foo("$y") ]} \U$z->{b}\E-}
 quote-operator qq
 content a @{[ foo("$y") ]} \U$z->{b}\E-
  operator @
  punctuation {
  punctuation [
  function foo
  punctuation (
  string "$y"
   content $y
    variable $y
  punctuation )
  punctuation ]
  punctuation }
  variable $z
  operator ->
  punctuation {
  quoted-word b
  punctuation }
TOKENS

tokens_are( <<'PERL', <<'TOKENS', "escaped delimiters don't shift the tokens after them" );
"\"\" $x \" $y"
PERL
string "\"\" $x \" $y"
 content \"\" $x \" $y
  variable $x
  variable $y
TOKENS

tokens_are( <<'PERL', <<'TOKENS', "other quotes" );
q(a); qw/a b/; `ls`; <$fh>; <STDIN>; <*.c>; <>
PERL
string q(a)
 quote-operator q
 content a
punctuation ;
word-list qw/a b/
 quote-operator qw
 content a b
punctuation ;
command `ls`
 content ls
punctuation ;
readline <$fh>
 variable $fh
punctuation ;
readline <STDIN>
 filehandle STDIN
punctuation ;
glob <*.c>
 content *.c
punctuation ;
readline <>
TOKENS

tokens_are( <<'PERL', <<'TOKENS', "empty quotes" );
""; qw(); //x; s{a}  # b
{}e; tr/a//d; "@{[ '' ]}"
PERL
string ""
 content
punctuation ;
word-list qw()
 quote-operator qw
 content
punctuation ;
match //x
 content
 modifiers x
punctuation ;
substitution s{a}  # b\n{}e
 quote-operator s
 content a
 comment # b
 replacement
 modifiers e
punctuation ;
transliteration tr/a//d
 quote-operator tr
 content a
 replacement
 modifiers d
punctuation ;
string "@{[ '' ]}"
 content @{[ '' ]}
  operator @
  punctuation {
  punctuation [
  string ''
   content
  punctuation ]
  punctuation }
TOKENS

tokens_are( <<'PERL', <<'TOKENS', "regular expressions" );
/a$/; m{(?#b)$x}gc; qr/c # d
  e/x
PERL
match /a$/
 content a$
punctuation ;
match m{(?#b)$x}gc
 quote-operator m
 content (?#b)$x
  comment (?#b)
  variable $x
 modifiers gc
punctuation ;
regex qr/c # d\n  e/x
 quote-operator qr
 content c # d\n  e
  comment # d
 modifiers x
TOKENS

tokens_are( <<'PERL', <<'TOKENS', "code in a regular expression" );
/a(?{ $x = 1 })b/
PERL
match /a(?{ $x = 1 })b/
 content a(?{ $x = 1 })b
  punctuation {
  variable $x
  operator =
  number 1
  punctuation }
TOKENS

tokens_are( <<'PERL', <<'TOKENS', "substitutions and transliterations" );
s/a/$x/g; s{b} {$y . "c"}ee; tr/a-z/b/d; y/a/b/
PERL
substitution s/a/$x/g
 quote-operator s
 content a
 replacement $x
  variable $x
 modifiers g
punctuation ;
substitution s{b} {$y . "c"}ee
 quote-operator s
 content b
 replacement $y . "c"
  variable $y
  operator .
  string "c"
   content c
 modifiers ee
punctuation ;
transliteration tr/a-z/b/d
 quote-operator tr
 content a-z
 replacement b
 modifiers d
punctuation ;
transliteration y/a/b/
 quote-operator y
 content a
 replacement b
TOKENS

tokens_are( <<'PERL', <<'TOKENS', "here-documents" );
foo(<<A, <<~'B'); # c
$x
A
  $y
  B
1
PERL
function foo
punctuation (
heredoc <<A
operator ,
heredoc <<~'B'
punctuation )
punctuation ;
comment # c
heredoc-text $x\n
 variable $x
heredoc-end A
heredoc-text   $y\n
heredoc-end B
number 1
TOKENS

tokens_are( <<'PERL', <<'TOKENS', "an indented here-document" );
<<~A;
    a $x
      b $y
    A
PERL
heredoc <<~A
punctuation ;
heredoc-text     a $x\n      b $y\n
 variable $x
 variable $y
heredoc-end A
TOKENS

tokens_are( "<<' A ', <<~'B ';\na\n A \n b\n B \n", <<"TOKENS", "here-documents that end with a word with spaces" );
heredoc <<' A '
operator ,
heredoc <<~'B '
punctuation ;
heredoc-text a\\n
heredoc-end  A\x20
heredoc-text  b\\n
heredoc-end B\x20
TOKENS

tokens_are( "s//\n<<' A ';\nb\n A \n/e", <<"TOKENS", "a here-document in a quote that ends with a word with spaces" );
substitution s//\\n<<' A ';\\nb\\n A \\n/e
 quote-operator s
 content
 replacement \\n<<' A ';\\nb\\n A \\n
  heredoc <<' A '
  punctuation ;
  heredoc-text b\\n
  heredoc-end  A\x20
 modifiers e
TOKENS

tokens_are( <<'PERL', <<'TOKENS', "a here-document inside of a quote" );
s/a/<<B . $x/e; $y
$z
B
PERL
substitution s/a/<<B . $x/e
 quote-operator s
 content a
 replacement <<B . $x
  heredoc <<B
  operator .
  variable $x
 modifiers e
punctuation ;
variable $y
heredoc-text $z\n
 variable $z
heredoc-end B
TOKENS

tokens_are( <<'PERL', <<'TOKENS', "a here-document whose text is inside of the quote" );
s{a}{
<<B . $x
$y
B
}e
PERL
substitution s{a}{\n<<B . $x\n$y\nB\n}e
 quote-operator s
 content a
 replacement \n<<B . $x\n$y\nB\n
  heredoc <<B
  operator .
  variable $x
  heredoc-text $y\n
   variable $y
  heredoc-end B
 modifiers e
TOKENS

tokens_are( <<'PERL', <<'TOKENS', "here-documents that start on different lines of one statement" );
foo(<<A,
a b
A
    <<B);
c
B
PERL
function foo
punctuation (
heredoc <<A
operator ,
heredoc-text a b\n
heredoc-end A
heredoc <<B
punctuation )
punctuation ;
heredoc-text c\n
heredoc-end B
TOKENS

tokens_are( <<'PERL', <<'TOKENS', "a string around the text of a here-document" );
foo(<<'A', "x $y
$a
A
$a z");
PERL
function foo
punctuation (
heredoc <<'A'
operator ,
string "x $y\n$a\nA\n$a z"
 content x $y\n$a\nA\n$a z
  variable $y
  heredoc-text $a\n
  heredoc-end A
  variable $a
punctuation )
punctuation ;
TOKENS

tokens_are( "\$x = <<A . 1;\r\na\r\n\$y\r\nA\r\n2;\r\n", <<'TOKENS', "a here-document with CRLF line ends" );
variable $x
operator =
heredoc <<A
operator .
number 1
punctuation ;
heredoc-text a\n$y\n
 variable $y
heredoc-end A
number 2
punctuation ;
TOKENS

tokens_are( <<'PERL', <<'TOKENS', "a string inside of a here-document" );
<<A;
@{[ "b $x" ]} $y
A
PERL
heredoc <<A
punctuation ;
heredoc-text @{[ "b $x" ]} $y\n
 operator @
 punctuation {
 punctuation [
 string "b $x"
  content b $x
   variable $x
 punctuation ]
 punctuation }
 variable $y
heredoc-end A
TOKENS

tokens_are( <<'PERL', <<'TOKENS', "a string inside of an indented here-document" );
<<~A;
  a
  @{[ "b $x" ]}
  A
PERL
heredoc <<~A
punctuation ;
heredoc-text   a\n  @{[ "b $x" ]}\n
 operator @
 punctuation {
 punctuation [
 string "b $x"
  content b $x
   variable $x
 punctuation ]
 punctuation }
heredoc-end A
TOKENS

tokens_are( <<'PERL', <<'TOKENS', "a here-document inside of another one" );
<<A;
@{[ <<B ]} $x
$y
B
$z
A
PERL
heredoc <<A
punctuation ;
heredoc-text @{[ <<B ]} $x\n$y\nB\n$z\n
 operator @
 punctuation {
 punctuation [
 heredoc <<B
 punctuation ]
 punctuation }
 variable $x
 heredoc-text $y\n
  variable $y
 heredoc-end B
 variable $z
heredoc-end A
TOKENS

tokens_are( <<'PERL', <<'TOKENS', "a string inside of a here-document inside of a quote" );
s{a}{
<<B
@{[ qq(b $x) ]}
B
}e
PERL
substitution s{a}{\n<<B\n@{[ qq(b $x) ]}\nB\n}e
 quote-operator s
 content a
 replacement \n<<B\n@{[ qq(b $x) ]}\nB\n
  heredoc <<B
  heredoc-text @{[ qq(b $x) ]}\n
   operator @
   punctuation {
   punctuation [
   string qq(b $x)
    quote-operator qq
    content b $x
     variable $x
   punctuation ]
   punctuation }
  heredoc-end B
 modifiers e
TOKENS

tokens_are( <<'PERL', <<'TOKENS', "a string around the text of a here-document inside of another one" );
<<A;
@{[ <<B, "c $x
$y
B
d $z" ]}
A
PERL
heredoc <<A
punctuation ;
heredoc-text @{[ <<B, "c $x\n$y\nB\nd $z" ]}\n
 operator @
 punctuation {
 punctuation [
 heredoc <<B
 operator ,
 string "c $x\n$y\nB\nd $z"
  content c $x\n$y\nB\nd $z
   variable $x
   heredoc-text $y\n
    variable $y
   heredoc-end B
   variable $z
 punctuation ]
 punctuation }
heredoc-end A
TOKENS

tokens_are( <<'PERL', <<'TOKENS', "two here-documents that start on the same line of another one, inside of a string" );
<<A;
@{[ "a" . <<B . <<C . "c $x
b
B
c
C
d $y" ]}
A
PERL
heredoc <<A
punctuation ;
heredoc-text @{[ "a" . <<B . <<C . "c $x\nb\nB\nc\nC\nd $y" ]}\n
 operator @
 punctuation {
 punctuation [
 string "a"
  content a
 operator .
 heredoc <<B
 operator .
 heredoc <<C
 operator .
 string "c $x\nb\nB\nc\nC\nd $y"
  content c $x\nb\nB\nc\nC\nd $y
   variable $x
   heredoc-text b\n
   heredoc-end B
   heredoc-text c\n
   heredoc-end C
   variable $y
 punctuation ]
 punctuation }
heredoc-end A
TOKENS

note "other text";

tokens_are( <<'PERL', <<'TOKENS', "comments and POD" );
#!perl
1; # a

=head1 b

c

=cut

2
PERL
comment #!perl
number 1
punctuation ;
comment # a
pod =head1 b\n\nc\n\n=cut
number 2
TOKENS

tokens_are( <<'PERL', <<'TOKENS', "POD at the end of the file" );
1;

=head1 a

b
PERL
number 1
punctuation ;
pod =head1 a\n\nb
TOKENS

tokens_are( <<'PERL', <<'TOKENS', "formats" );
format STDOUT =
# a
@<< @>>
$x, $y
b
.
PERL
keyword format
format-name STDOUT
operator =
comment # a
format-line @<< @>>
variable $x
operator ,
variable $y
format-line b
punctuation .
TOKENS

tokens_are( <<'PERL', <<'TOKENS', "nothing after __END__" );
1;
__END__
2;
PERL
number 1
punctuation ;
end-marker __END__
TOKENS

tokens_are( "1; # \xe4\n\"\xe4 \$x\"", <<"TOKENS", "columns are counted in bytes" );
number 1
punctuation ;
comment # \xe4
string "\xe4 \$x"
 content \xe4 \$x
  variable \$x
TOKENS

# UTF-EBCDIC has other bytes for it.
tokens_are( "\xef\xbb\xbf1", <<"TOKENS", "a byte order mark" ) if $::IS_ASCII;
bom \xef\xbb\xbf
number 1
TOKENS

tokens_are( "1;\n#line 100 \"foo\"\n\n2;", <<'TOKENS', "#line comments don't change the positions" );
number 1
punctuation ;
comment #line 100 "foo"
number 2
punctuation ;
TOKENS

tokens_are( "print", <<'TOKENS', "text that is added by -n", "-n" );
builtin print
TOKENS

tokens_are( "#!perl -n\nprint", <<'TOKENS', "text that is added by -n in the first line" );
comment #!perl -n
builtin print
TOKENS

tokens_are( "junk\n#!perl\n\$x", <<'TOKENS', "text before the #! line with -x", "-x" );
comment #!perl
variable $x
TOKENS

SKIP: {
    skip "no XS::APItest", 1 if !eval { require XS::APItest };
    tokens_are( <<'PERL', <<'TOKENS', "text that a keyword plugin reads" );
use XS::APItest "rpn"; my $x; rpn($x 1 # a
+)
PERL
keyword use
package XS::APItest
string "rpn"
 content rpn
punctuation ;
keyword my
variable $x
punctuation ;
keyword rpn
plugin ($x
plugin 1
comment # a
plugin +)
TOKENS
}

note "directives";

is( dump_of("1;"), <<"DUMP", "the format of a dump" );
%perl-tokens\t1
%file\t$script
number\t1\t0\t1\t1
punctuation\t1\t1\t1\t2
%end\tcomplete
DUMP

is( dump_of("1; }; 2;"), <<"DUMP", "a syntax error ends the tokens" );
%perl-tokens\t1
%file\t$script
number\t1\t0\t1\t1
punctuation\t1\t1\t1\t2
punctuation\t1\t3\t1\t4
%end\tincomplete
DUMP

is( part_for( $script, dump_of("use strict; \$x;\n1") ), <<"DUMP", "an error that lets perl read on doesn't end the tokens" );
%file\t$script
keyword\t1\t0\t1\t3
package\t1\t4\t1\t10
punctuation\t1\t10\t1\t11
variable\t1\t12\t1\t14
punctuation\t1\t14\t1\t15
number\t2\t0\t2\t1
%end\terrors
DUMP

like(
    dump_of("1;\nBEGIN { require Filter::Util::Call; Filter::Util::Call::filter_add(sub { Filter::Util::Call::filter_read() }) }\n2;"),
    qr/^%filtered\t3\n/m,
    "a source filter is reported with the first line it can change"
) if !is_miniperl();

{
    open my $module, ">", "$script.pm" or die "$script.pm: $!";
    print $module "2;";
    close $module or die "$script.pm: $!";
    is( dump_of("BEGIN { require './$script.pm' }") =~ s/^\w.*\n//gmr, <<"DUMP", "a loaded file is written before the one that loads it" );
%perl-tokens\t1
%file\t./$script.pm
%end\tcomplete
%perl-tokens\t1
%file\t$script
%end\tcomplete
DUMP
    unlink "$script.pm";
}

is( dump_of("eval 'foo'"), dump_of("eval 'bar'"), "the code of a string eval isn't written" );

is( dump_of( "1", "-T" ), "", "the variable is ignored in taint mode" )
    if ${^TAINT} || run_perl( switches => ["-T"], prog => "print 1", stderr => 1 ) eq "1";

{
    local $ENV{PERL_DUMP_TOKENS} = "no_such_folder/tokens";
    like(
        run_perl( prog => "print 1", stderr => 1 ),
        qr/^Can't open PERL_DUMP_TOKENS file "no_such_folder\/tokens": .*1/s,
        "a file that can't be opened causes a warning, and perl continues"
    );
}

note "larger files, of which all text has to be known";

known_text_ok("comp/parser.t");
known_text_ok("op/heredoc.t");
known_text_ok("op/lex.t");
known_text_ok("op/signatures.t");
known_text_ok("op/write.t");
known_text_ok("re/pat.t");
known_text_ok("re/subst.t");
known_text_ok("../lib/perl5db.pl");

done_testing();

# Compares the tokens of some code with lines that hold the kind and the text
# of a token, after one space for each token that contains it.
sub tokens_are {
    my ( $code, $expected, $name, @switches ) = @_;
    local $::Level = $::Level + 1;
    is( tokens_with_text( part_for( $script, dump_of( $code, @switches ) ), $code ), $expected, $name );
}

sub dump_of {
    my ( $code, @switches ) = @_;
    open my $out, ">:raw", $script or die "$script: $!";
    print $out $code;
    close $out or die "$script: $!";
    return dump_of_file( $script, @switches );
}

sub dump_of_file {
    my ( $file, @switches ) = @_;
    unlink $dump;
    {
        local $ENV{PERL_DUMP_TOKENS} = $dump;
        run_perl( switches => [ "-c", @switches ], progfile => $file, stderr => 1 );
    }
    open my $in, "<:raw", $dump or return "";
    local $/;
    return scalar <$in>;
}

# The files that a file loads come before it.
sub part_for {
    my ( $file, $dump_text ) = @_;
    return $dump_text =~ /(^%file\t\Q$file\E\n(?:(?!%file).*\n)*)\z/m ? $1 : "";
}

sub tokens_with_text {
    my ( $dump_text, $code ) = @_;
    # The :crlf layer removes these before perl counts the columns.
    $code =~ s/\r\n/\n/g if $^O eq "MSWin32";
    my @lines = split /^/, $code;
    my ( $result, @ends ) = ("");
    for ( $dump_text =~ /^([a-z].*)\n/gm ) {
        my ( $kind, $line, $column, $end_line, $end_column ) = split /\t/;
        my $start = length( join "", @lines[ 0 .. $line - 2 ] ) + $column;
        my $end   = length( join "", @lines[ 0 .. $end_line - 2 ] ) + $end_column;
        pop @ends while @ends && $ends[-1] <= $start;
        my $text = substr( $code, $start, $end - $start ) =~ s/\r?\n/\\n/gr;
        $result .= " " x @ends . ( length $text ? "$kind $text\n" : "$kind\n" );
        push @ends, $end;
    }
    return $result;
}

# Checks that the tokens of a file contain each other or don't overlap, that
# there is text between them only where whitespace is, and that none is
# unknown.
sub known_text_ok {
    my ($file) = @_;
    local $::Level = $::Level + 1;
    open my $in, "<:raw", $file or die "$file: $!";
    my @lines = <$in>;
    my $code  = join "", @lines;
    my @line_starts = (0);
    push @line_starts, $line_starts[-1] + length for @lines;

    my $dump_text = part_for( $file, dump_of_file($file) );
    my ( $covered, @ends, @problems ) = (0);
    for ( $dump_text =~ /^([a-z].*)\n/gm ) {
        my ( $kind, $line, $column, $end_line, $end_column ) = split /\t/;
        my $start = $line_starts[ $line - 1 ] + $column;
        my $end   = $line_starts[ $end_line - 1 ] + $end_column;
        pop @ends while @ends && $ends[-1] <= $start;
        push @problems, "unknown at $line:$column" if $kind eq "unknown";
        push @problems, "overlap at $line:$column" if @ends && $ends[-1] < $end;
        push @problems, "gap before $line:$column"
            if $start > $covered && substr( $code, $covered, $start - $covered ) =~ /\S/;
        $covered = $end if $end > $covered;
        push @ends, $end;
    }
    push @problems, "not complete" if $dump_text !~ /^%end\tcomplete$/m;
    is( "@problems[ 0 .. ( $#problems > 9 ? 9 : $#problems ) ]", "", "all text of $file is known" );
}
