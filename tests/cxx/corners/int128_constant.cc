typedef __int128 S; typedef unsigned __int128 U;
static_assert((U)-1 != 0, "0"); static_assert((U)5 / 3 == 1, "1");
static_assert((U)-1 / 3 % 1000 == 485, "a"); static_assert((S)-7 / 2 == -3, "b"); static_assert((S)-7 % 2 == -1, "c");
int main() { return 0; }
