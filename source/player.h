void pl_init(void);
int pl_play(const char *path);
void pl_stop(void);
void pl_pause(void);
void pl_update(void);
int pl_state(void); // 0 stop, 1 play, 2 pause, 3 finished
int pl_seconds(void);
int pl_rate(void);
int pl_drops(void);
