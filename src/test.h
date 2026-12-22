/* test.h - what the test files share. test.c holds main. */
#ifndef TEST_H
#define TEST_H
#include "world.h"

int check(int ok, const char *file, int line, const char *what);
/* evaluates to whether c held, so a test can stop when the rest depends on it */
#define CHECK(c) check(!!(c), __FILE__, __LINE__, #c)

Placement unit_at(UnitType type, int x, int y);   /* with its type's default order */

void test_campaign(void);   /* test_campaign.c */

#endif
