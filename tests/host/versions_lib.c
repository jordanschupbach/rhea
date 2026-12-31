int inner(void) { return 7; } /* made local by the version script */
int first(void) { return inner() + 1; }
int second(void) { return inner() + 2; }
int api_third = 3;
