/* Sangeeta Sinha | VigilAI Solutions LLC */
#include <stdio.h>
#include <string.h>

/* Entry points in demo.c. */
extern int ig_demo_run(int fast);
extern int ig_demo_run_continuous(void);
extern int ig_demo_verify(const char *path);

static void ig_usage(const char *prog)
{
    printf("usage:\n");
    printf("  %s demo [--fast]     run the scripted demo\n", prog);
    printf("  %s verify <logfile>  check an audit log chain\n", prog);
    printf("  %s run               continuous run with a fault schedule (Ctrl-C to stop)\n", prog);
}

int main(int argc, char **argv)
{
    if (argc >= 2 && strcmp(argv[1], "demo") == 0) {
        int fast = 0;
        if (argc >= 3 && strcmp(argv[2], "--fast") == 0) {
            fast = 1;
        } else if (argc >= 3) {
            fprintf(stderr, "unknown option: %s\n", argv[2]);
            ig_usage(argv[0]);
            return 1;
        }
        return ig_demo_run(fast);
    }
    if (argc >= 2 && strcmp(argv[1], "verify") == 0) {
        if (argc != 3) {
            fprintf(stderr, "verify needs a log file\n");
            ig_usage(argv[0]);
            return 1;
        }
        return ig_demo_verify(argv[2]);
    }
    if (argc >= 2 && strcmp(argv[1], "run") == 0) {
        return ig_demo_run_continuous();
    }
    ig_usage(argv[0]);
    return 1;
}
