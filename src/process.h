#ifndef PROCESS_H
#define PROCESS_H

#define NPROC 8
#define NAME_LENGTH 16

/* Process states */
#define TERMINATED 0
#define READY 1
#define CURRENT 2
#define BLOCKED 3

/* IPC: per-process message queue size */
#define MSGQ_SIZE 4

#include "types.h"

struct pcb {
    int pid;
    int state;
    char name[NAME_LENGTH];
    void (*entry)(void);
    void *stack_base;
    uint32_t esp;

    /* IPC message queue (circular buffer) */
    int msgq[MSGQ_SIZE];
    int msg_head;   /* next slot to read  */
    int msg_tail;   /* next slot to write */
    int msg_count;  /* messages waiting   */
};

/* Core process manager */
int create_proc(char *name, void (*entry)(void));
int get_state(int pid);
int terminate_process(int pid);
int set_state(int pid, int state);
int get_current(void);
int create_null_proc(void);     /* kmain becomes pid 0 (null process) */

/* BLOCKED state support */
int block_process(int pid);
int unblock_process(int pid);

/* Utility functions */
const char *state_name(int state);
int get_pid_by_name(const char *name);
int proc_count(void);
void print_proc_table(void);

/* IPC (message queue) */
int send_msg(int dest_pid, int msg);
int recv_msg(int pid, int *msg);
int msg_pending(int pid);

#endif