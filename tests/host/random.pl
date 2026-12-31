# Writes a random C program without undefined behaviour; argument: its number. For random.sh.
my $seed = shift; srand($seed);
my @t = ("signed char","unsigned char","short","unsigned short","int","unsigned","long","unsigned long","float","double");
my @isf = (0) x 8; push @isf, 1, 1;
my (@v, $depth); my $o = "";
sub r { int rand $_[0] } sub pick { $_[r(scalar @_)] }
sub var { my $f = shift; my @c = grep { !defined $f || $isf[$_->[1]] == $f } @v; $c[r(scalar @c)] }
sub iconst { pick(0, 1, 2, 3, 5, 7, 8, 16, 100, 127, 128, 255, 256, 1000, 32767, 65535, 65536, 2147483647, "0x80000000u", "0xffffffffu", "4294967296l", "0x7fffffffffffffffl", "-1", "-7", "-128", "(-2147483647-1)", r(1000000)) }
sub fconst { pick("0.0", "1.0", "0.5f", "-2.25", "3.5f", "1e10", "-1e-3f", "123456.789", "16777217.0") }
sub ie { my $d = shift;
    return r(4) ? var(0)->[0] : "(" . iconst() . ")" if $d <= 0;
    my $k = r(20); my ($a, $b);
    if ($k < 8) { return "(" . ie($d-1) . pick(" + "," - "," * "," & "," | "," ^ ") . ie($d-1) . ")" }
    if ($k < 9) { $b = pick(2, 3, 4, 7, 8, 10, 16, 1000, "7u", "8ul", "-3"); return "(" . ie($d-1) . pick(" / ", " % ") . "$b)" }
    if ($k < 10) { $a = ie($d-1); $b = ie($d-1); return "SAFE" . pick("DIV","REM") . "($a, $b)" }
    if ($k < 12) { return "(" . ie($d-1) . pick(" << "," >> ") . pick(r(31), "(" . ie($d-1) . " & 31)") . ")" }
    if ($k < 14) { my $f = r(4) == 0; return "(" . ($f ? fe($d-1) : ie($d-1)) . pick(" < "," > "," <= "," >= "," == "," != ") . ($f ? fe($d-1) : ie($d-1)) . ")" }
    if ($k < 15) { return "(" . ie($d-1) . pick(" && "," || ") . ie($d-1) . ")" }
    if ($k < 16) { return pick("-","~","!") . "(" . ie($d-1) . ")" }
    if ($k < 17) { return "(" . ie($d-1) . " ? " . ie($d-1) . " : " . ie($d-1) . ")" }
    if ($k < 18) { return "(" . $t[r(8)] . ")(" . ie($d-1) . ")" }
    if ($k < 19) { return "f" . r(3) . "(" . ie($d-1) . ", " . ie($d-1) . ", " . fe($d-1) . ")" }
    return "a[(" . ie($d-1) . ") & 15]" }
sub fe { my $d = shift;
    return r(3) ? var(1)->[0] : "(" . fconst() . ")" if $d <= 0;
    my $k = r(9);
    if ($k < 4) { return "(" . fe($d-1) . pick(" + "," - "," * "," / ") . fe($d-1) . ")" }
    if ($k < 5) { return "(" . pick("float","double") . ")(" . (r(2) ? ie($d-1) : fe($d-1)) . ")" }
    if ($k < 6) { return "-(" . fe($d-1) . ")" }
    if ($k < 7) { return "(" . ie($d-1) . " ? " . fe($d-1) . " : " . fe($d-1) . ")" }
    if ($k < 8) { return "g(" . ie($d-1) . ", " . fe($d-1) . ", " . fe($d-1) . ")" }
    return "b[(" . ie($d-1) . ") & 7]" }
my $loop = 0;
sub st { my ($d, $in) = @_; my $p = "    " x $in; my $k = r(14);
    if ($k < 6) { my $x = var(); my $f = $isf[$x->[1]]; return $p . $x->[0] . ($f ? pick(" = "," += "," -= "," *= ") : pick(" = "," = "," += "," -= "," *= "," ^= "," |= "," &= ")) . ($f ? "TAME(" . fe(3) . ")" : ie(3)) . ";\n" }
    if ($k < 7) { return "${p}a[(" . ie(2) . ") & 15] " . pick("=","+=","^=") . " " . ie(3) . ";\n" }
    if ($k < 8) { return "${p}b[(" . ie(2) . ") & 7] = TAME(" . fe(3) . ");\n" }
    if ($k < 9) { my $x = var(0); return $p . pick($x->[0] . "++", "--" . $x->[0]) . ";\n" }
    if ($d <= 0) { return "${p}s.m" . r(4) . " += " . ie(2) . ";\n" }
    if ($k < 11) { return "${p}if (" . ie(3) . ") {\n" . join("", map { st($d-1, $in+1) } 1..1+r(3)) . "$p} else {\n" . st($d-1, $in+1) . "$p}\n" }
    if ($k < 13) { my $i = "i" . $loop++; my $n = 1 + r(5); return "${p}{ int $i; for ($i = 0; $i < $n; $i++) {\n" . join("", map { st($d-1, $in+1) } 1..1+r(3)) . (r(3) ? "" : "$p    if (" . ie(2) . ") " . pick("break", "continue") . ";\n") . "$p} }\n" }
    return "${p}switch ((" . ie(2) . ") & 7) {\n" . join("", map { "${p}case $_:\n" . st($d-1, $in+1) . (r(3) ? "$p    break;\n" : "") } 0..3) . "${p}default:\n" . st($d-1, $in+1) . "$p}\n" }
my @glob = map { ["v$_", $_ % 10] } 0..13;
$o .= "#include <stdio.h>\n#include <string.h>\n#include <stdint.h>\n#define SAFEDIV(a, b) ((b) == 0 || (b) == -1 ? (a) : (a) / (b))\n#define SAFEREM(a, b) ((b) == 0 || (b) == -1 ? (a) : (a) % (b))\n";
$o .= "static double tame(double x) { return x == x && x < 1e12 && x > -1e12 ? x : 1.5; }\n#define TAME(x) tame(x)\nstruct S { signed m0 : 7; unsigned m1 : 13; long m2 : 40; unsigned m3 : 32; double d; };\n";
$o .= "static $t[$_->[1]] $_->[0] = " . ($isf[$_->[1]] ? fconst() : r(200) - 100) . ";\n" for @glob;
$o .= "static int a[16]; static double b[8]; static struct S s;\n";
for my $f (0..2) { @v = (["p", r(8)], ["q", r(8)], ["x", 8 + r(2)], ["y", 9], map { ["w$_", $_] } 0..9);
    my ($pt, $qt, $xt) = map { $t[$v[$_]->[1]] } 0..2;
    my $calls = $o; my $body = "    double y = x; y = TAME(y * 2);\n" . ($f ? "" : "    if (depth > 3) return p; depth++;\n");
    $body =~ s/depth/depth/g;
    my $c = join("", map { st(1, 1) } 1..3);
    $c =~ s/\bf(\d)\(([^()]|(\((?:[^()]++|(?3))*\)))*\)/"(p)"/ge; $c =~ s/\bg\(([^()]|(\((?:[^()]++|(?2))*\)))*\)/"(x)"/ge;
    $o .= "static $t[r(8)] f$f($pt p, $qt q, $xt x) {\n    double y = tame(x) * 2; int a[16] = {1, 2, 3, 500}; double b[8] = {0.5, 2}; struct S s = {1, 2, 3, 4};\n" . join("", map { "    $t[$_] w$_ = " . ($_ < 8 ? "p + $_" : "x") . ";\n" } 0..9) . "$c    return p + q * 3 + (y > 1);\n}\n" }
$o .= "static double g(int k, float x, double y) { return k & 1 ? tame(x) + 1 : tame(y) - k; }\n";
@v = (@glob, map { ["l$_", r(10)] } 0..9); 
for my $m (0..2) { my @l = map { ["l$_", r(10)] } 0..11; @v = (@glob, @l);
    $o .= "static void m$m(void) {\n" . join("", map { "    $t[$_->[1]] $_->[0] = " . ($isf[$_->[1]] ? fconst() : r(100)) . ";\n" } @l) . join("", map { st(3, 1) } 1..12);
    $o .= "    printf(\"" . join(" ", map { $isf[$_->[1]] ? "%.9g" : "%ld" } @l) . "\\n\"" . join("", map { $isf[$_->[1]] ? ", tame($_->[0])" : ", (long)$_->[0]" } @l) . ");\n}\n" }
$o .= "int main(void) {\n    int i;\n    for (i = 0; i < 16; i++) a[i] = i * 77 - 300;\n    for (i = 0; i < 8; i++) b[i] = i / 4.0 - 1;\n    for (i = 0; i < 3; i++) { m0(); m1(); m2(); }\n";
$o .= "    printf(\"%ld\\n\", (long)$_->[0]);\n" for grep { !$isf[$_->[1]] } @glob; $o .= "    printf(\"%.9g\\n\", tame($_->[0]));\n" for grep { $isf[$_->[1]] } @glob;
$o .= "    for (i = 0; i < 16; i++) printf(\"%d \", a[i]);\n    for (i = 0; i < 8; i++) printf(\"%.9g \", b[i]);\n    printf(\"%d %u %ld %u\\n\", s.m0, s.m1, (long)s.m2, s.m3);\n    return 0;\n}\n";
print $o;
