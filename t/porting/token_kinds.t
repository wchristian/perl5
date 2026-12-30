#!./perl

# Checks that S_kind_of_token() in tokdump.c lists every token code of the
# parser, so that PERL_DUMP_TOKENS doesn't report a new one as "unknown".

BEGIN {
    chdir "t" if -d "t";
    require "./test.pl";
    set_up_inc("../lib");
}

use strict;
use warnings;

my ($token_codes)  = slurp("../perly.h") =~ /enum yytokentype\s*\{(.*?)\};/s;
my ($token_kinds)  = slurp("../tokdump.c") =~ /^S_kind_of_token\((.*?)^\}/ms;
my @token_codes    = $token_codes =~ /^\s*(\w+) = -?\d+/mg;
my %has_kind       = map { $_ => 1 } $token_kinds =~ /\bcase (\w+):/g;
my @without_kind   = grep !$has_kind{$_}, @token_codes;

cmp_ok( scalar @token_codes, ">", 100, "perly.h has token codes" );
is( "@without_kind", "", "S_kind_of_token() lists all token codes" )
    or diag("Say there what these tokens are, or that the lexer says it.");

done_testing();

sub slurp {
    my ($file) = @_;
    open my $in, "<", $file or die "$file: $!";
    local $/;
    return scalar <$in>;
}
