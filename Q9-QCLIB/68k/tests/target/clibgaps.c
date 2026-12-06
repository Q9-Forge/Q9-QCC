/*-------------------------------------------------------------------------------------------------
 * File:        clibgaps.c
 *
 * Description: Target test of assert (with and without NDEBUG), _os_getime, _os_ticks, _os_setcrc,
 *              _os_gs_fdaddr and sethostname. Every case prints one line "CASE <name>: ok" or
 *              "CASE <name>: fail ..."; the last line is "done <failures>". With the argument
 *              -a the program ends with a failing assert instead (the message is checked by
 *              tests/clibgaps68k.sh). sethostname changes the host name and sets the old one
 *              again at the end.
 * Owner:       afoe / cla
 * Version:     0.10
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-06| 0.10| Initial version                                                          | cla
 *---------+-----+--------------------------------------------------------------------------+------
 */
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <types.h>
#include <module.h>
#include <rbf.h>
#include <modes.h>
#include <SPF/BSD/netdb.h>

/* first inclusion with NDEBUG: assert must not evaluate its condition */
#define NDEBUG
#include <assert.h>

/*-------------------------------------------------------------------------------------------------
 * Function:    ndebug_assert
 * Description: Use assert while NDEBUG is defined: the condition has a side effect and is false.
 * Parameter:   int *count                             incremented if the condition is evaluated
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void ndebug_assert(int *count)
{
	assert(++*count == 100);
}

/* second inclusion without NDEBUG: assert is active again */
#undef NDEBUG
#include <assert.h>

#define T_NAME_SIZE   80     /* buffer for a host name */
#define T_LONG_NAME   120    /* length of a name that does not fit into any host name entry */
#define T_TICKS_SHIFT 16     /* tick rate in the upper word of the tick values */
#define T_TICKS_MASK  65535  /* current tick in the lower word */
#define T_RATE_MAX    10000  /* plausible upper bound of the tick rate per second */
#define T_E_UNKSVC    208    /* QErr$UnkSvc */
#define T_E_PARAM     225    /* QErr$Param */
#define T_UNCHANGED   0x55aa55aaU /* marker: result left unchanged */
#define T_CRC_SIZE    3      /* module check sum at the end of a module */
#define T_SIZE_FIELD  4      /* module header field with the module size */

/* errno of the process: QCC code cannot address the errno variable of the startup code
   directly, the library hands out its address */
extern int *_q9_errnop(void);
#define T_ERRNO *_q9_errnop()

/* tick values of Q$Time (extra_time.a) */
extern unsigned int _os_ticks(void);

int failures;

/*-------------------------------------------------------------------------------------------------
 * Function:    report
 * Description: Print the result line of one case and count failures.
 * Parameter:   const char *name                      name of the case
 *              int good                              1 if the case passed
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void report(const char *name, int good)
{
	if (good) {
		printf("CASE %s: ok\n", name);
	} else {
		printf("CASE %s: fail\n", name);
		failures++;
	}
}

/*-------------------------------------------------------------------------------------------------
 * Function:    crc_of
 * Description: Read the check sum of a module (its last three bytes) as one number.
 * Parameter:   mh_com *module                        module header
 * Return:      unsigned int                          check sum
 *-------------------------------------------------------------------------------------------------*/
static unsigned int crc_of(mh_com *module)
{
	char *head;
	unsigned int size;
	unsigned char *p;

	head = (char *)module;
	size = *(unsigned int *)(head + T_SIZE_FIELD);
	p = (unsigned char *)(head + size - T_CRC_SIZE);
	return (p[0] << 16) | (p[1] << 8) | p[2];
}

/*-------------------------------------------------------------------------------------------------
 * Function:    test_assert
 * Description: assert with NDEBUG (condition not evaluated) and without (true condition passes).
 * Parameter:   void
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void test_assert(void)
{
	int count;

	count = 0;
	ndebug_assert(&count);
	report("assert NDEBUG not evaluated", count == 0);
	assert(count == 0);
	assert(strcmp("a,b", "a,b") == 0);
	report("assert true passes", 1);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    test_getime
 * Description: _os_getime against time() and the plausibility of the tick values; _os_ticks
 *              returns the same tick rate.
 * Parameter:   void
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void test_getime(void)
{
	time_t seconds;
	time_t now;
	u_int32 ticks;
	u_int32 rate;
	u_int32 tick;
	int err;

	seconds = 0;
	ticks = 0;
	err = _os_getime(&seconds, &ticks);
	now = time(0);
	rate = ticks >> T_TICKS_SHIFT;
	tick = ticks & T_TICKS_MASK;
	printf("getime err %d seconds %ld time %ld rate %u tick %u\n", err, (long)seconds, (long)now,
	       (unsigned int)rate, (unsigned int)tick);
	report("_os_getime no error", err == 0);
	report("_os_getime equals time()", now - seconds >= 0 && now - seconds <= 1);
	report("_os_getime tick values", rate > 0 && rate <= T_RATE_MAX && tick < rate);
	err = _os_getime(0, 0);
	report("_os_getime null pointers", err == 0);
	ticks = _os_ticks();
	printf("ticks rate %u tick %u\n", (unsigned int)(ticks >> T_TICKS_SHIFT),
	       (unsigned int)(ticks & T_TICKS_MASK));
	report("_os_ticks same tick rate", ticks >> T_TICKS_SHIFT == rate);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    test_setcrc
 * Description: _os_setcrc on an unchanged data module must reproduce its check sum.
 * Parameter:   void
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void test_setcrc(void)
{
	char *name;
	mh_com *head;
	void *entry;
	unsigned short type_lang;
	unsigned short attr_rev;
	unsigned int before;
	unsigned int after;
	int err;

	name = "inetdb";
	err = _os_link(&name, &head, &entry, &type_lang, &attr_rev);
	if (err != 0) {
		printf("link inetdb error %d\n", err);
		report("_os_setcrc", 0);
		return;
	}
	before = crc_of(head);
	err = _os_setcrc(head);
	after = crc_of(head);
	printf("setcrc err %d crc %06x -> %06x\n", err, before, after);
	report("_os_setcrc keeps a valid check sum", err == 0 && before == after);
	_os_unlink(head);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    test_fdaddr
 * Description: _os_gs_fdaddr returns QErr$UnkSvc on 68k and leaves the result unchanged.
 * Parameter:   void
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void test_fdaddr(void)
{
	path_id path;
	u_int32 address;
	int err;

	err = _os_open("/dd/SYS/password", FAM_READ, &path);
	if (err != 0) {
		printf("open error %d\n", err);
		report("_os_gs_fdaddr open", 0);
		return;
	}
	address = T_UNCHANGED;
	err = _os_gs_fdaddr(path, &address);
	_os_close(path);
	printf("fdaddr err %d\n", err);
	report("_os_gs_fdaddr QErr$UnkSvc", err == T_E_UNKSVC && address == T_UNCHANGED);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    test_sethostname
 * Description: sethostname: new name, length limit, refused names, valid check sum afterwards,
 *              and the old name set again.
 * Parameter:   void
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void test_sethostname(void)
{
	char old[T_NAME_SIZE];
	char now[T_NAME_SIZE];
	char lengthy[T_LONG_NAME + 1];
	char *name;
	mh_com *head;
	void *entry;
	unsigned short type_lang;
	unsigned short attr_rev;
	unsigned int crc;
	int r;
	int i;

	r = gethostname(old, T_NAME_SIZE);
	printf("old host name '%s'\n", old);
	report("gethostname", r == 0);

	r = sethostname("q9-clibtest", strlen("q9-clibtest"));
	gethostname(now, T_NAME_SIZE);
	printf("after set '%s'\n", now);
	report("sethostname new name", r == 0 && strcmp(now, "q9-clibtest") == 0);

	name = "inetdb2";
	if (_os_link(&name, &head, &entry, &type_lang, &attr_rev) == 0) {
		crc = crc_of(head);
		_os_setcrc(head);
		report("sethostname check sum valid", crc == crc_of(head));
		_os_unlink(head);
	} else {
		report("sethostname check sum valid", 0);
	}

	r = sethostname("abcdef", 3);
	gethostname(now, T_NAME_SIZE);
	report("sethostname length limit", r == 0 && strcmp(now, "abc") == 0);

	for (i = 0; i < T_LONG_NAME; i++)
		lengthy[i] = 'x';
	lengthy[T_LONG_NAME] = 0;
	T_ERRNO = 0;
	r = sethostname(lengthy, T_LONG_NAME);
	gethostname(now, T_NAME_SIZE);
	printf("too long: r %d errno %d\n", r, T_ERRNO);
	report("sethostname too long refused", r == -1 && T_ERRNO == T_E_PARAM && strcmp(now, "abc") == 0);

	T_ERRNO = 0;
	r = sethostname("", 0);
	report("sethostname empty refused", r == -1 && T_ERRNO == T_E_PARAM);

	r = sethostname(old, strlen(old));
	gethostname(now, T_NAME_SIZE);
	printf("restored '%s'\n", now);
	report("sethostname old name again", r == 0 && strcmp(now, old) == 0);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    main
 * Description: Run all cases, or with -a end with a failing assert.
 * Parameter:   int argc                              number of arguments
 *              char **argv                           arguments
 * Return:      int                                   0 if all cases passed, 1 otherwise
 *-------------------------------------------------------------------------------------------------*/
int main(int argc, char **argv)
{
	if (argc > 1 && strcmp(argv[1], "-a") == 0) {
		printf("assert must fail now\n");
		assert(argc < 0);
		printf("not reached\n");
		return 0;
	}
	test_assert();
	test_getime();
	test_setcrc();
	test_fdaddr();
	test_sethostname();
	printf("done %d\n", failures);
	return failures != 0;
}
