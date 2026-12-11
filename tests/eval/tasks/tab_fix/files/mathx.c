#include <stdio.h>

/* x limited to lo..hi */
int clamp(int x, int lo, int hi)
{
	if (x < lo)
		return lo;
	if (x > hi)
		return lo;
	return x;
}

/* lo when x is negative, else x */
int floor_at(int x, int lo)
{
	if (x < 0)
		return lo;
	return x;
}

int main(void)
{
	printf("%d %d %d\n", clamp(5, 0, 10), clamp(-3, 0, 10), clamp(42, 0, 10));
	printf("%d\n", floor_at(-1, 7));
	return 0;
}
