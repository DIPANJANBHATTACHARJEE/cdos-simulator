/*
 * OS Simulator Project: User-Space Cooperative Multithreading
 * File: os_simulator.c
 *
 * Implements: TCB, Priority Scheduler, Semaphores, and DEADLOCK AVOIDANCE (Banker's Algorithm)
 */

#include <stdio.h>
#include <stdlib.h>
#include <ucontext.h> 
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

// --- Configuration Constants ---
#define STACK_SIZE 8192
#define MAX_THREADS 10
#define NUM_RESOURCES 3 // Resource Types: A, B, C

// --- Thread State Enum ---
typedef enum {
    READY,      
    RUNNING,    
    BLOCKED,    
    TERMINATED  
} thread_state_t;

// --- Thread Control Block (TCB) ---
typedef struct tcb {
    int id;
    ucontext_t context; 
    char *stack;        
    thread_state_t state;
    int priority;       
    
    // Banker's Algorithm Data (Allocated/Max/Need will be stored in global arrays)
    struct tcb *next; 
} tcb_t;

// --- Semaphore Structure (Kept for compatibility, though Banker's replaces its role) ---
typedef struct semaphore {
    int value;               
    tcb_t *wait_queue_head;  
} semaphore_t;


// ----------------------------------------------------------------------
// ---------------------- GLOBAL MANAGEMENT VARIABLES ---------------------
// ----------------------------------------------------------------------
tcb_t *ready_queue_head = NULL; 
tcb_t *running_thread = NULL;   
ucontext_t main_context;        
int next_thread_id = 1;         

// Banker's Algorithm Matrices and Vectors
int Available[NUM_RESOURCES];    // Available resources
int Max[MAX_THREADS][NUM_RESOURCES]; // Max required resources
int Allocation[MAX_THREADS][NUM_RESOURCES]; // Currently held resources
int Need[MAX_THREADS][NUM_RESOURCES];     // Remaining resources needed (Max - Allocation)
int num_threads_created = 0; // Tracks the number of threads for array indexing

// ----------------------------------------------------------------------
// ---------------------- FUNCTION PROTOTYPES ---------------------------
// ----------------------------------------------------------------------
void schedule();
void thread_yield();
void thread_exit();
void add_to_ready_queue(tcb_t *thread);
tcb_t* thread_create(void (*function)(void), int priority, int max_resources[NUM_RESOURCES]);
tcb_t* get_next_thread();
void dispatch_loop();

// Banker's Functions
bool is_safe();
bool request_resources(tcb_t *thread, int request[NUM_RESOURCES]);
void release_resources(tcb_t *thread);


// ----------------------------------------------------------------------
// ---------------------- DEADLOCK AVOIDANCE (BANKER'S) FUNCTIONS ---------------------
// ----------------------------------------------------------------------

// Implements the core safety check: Is the system in a safe state?
bool is_safe() {
    int work[NUM_RESOURCES];
    for (int i = 0; i < NUM_RESOURCES; i++) {
        work[i] = Available[i];
    }

    bool finish[MAX_THREADS] = {false};
    int safe_sequence[MAX_THREADS];
    int count = 0;
    int cycle = 0;

    printf("[BANKER]: Starting Safety Algorithm check...\n");

    // Attempt to find a safe sequence
    while (count < num_threads_created && cycle < num_threads_created * 2) {
        bool found = false;
        
        for (int i = 0; i < num_threads_created; i++) {
            // Check if thread 'i' is not finished AND its need <= work
            if (finish[i] == false) {
                bool possible = true;
                for (int j = 0; j < NUM_RESOURCES; j++) {
                    if (Need[i][j] > work[j]) {
                        possible = false;
                        break;
                    }
                }

                if (possible) {
                    // This thread can finish, so simulate resource release
                    for (int j = 0; j < NUM_RESOURCES; j++) {
                        work[j] += Allocation[i][j];
                    }
                    safe_sequence[count] = i + 1; // Thread ID starts at 1
                    finish[i] = true;
                    found = true;
                    count++;
                }
            }
        }
        
        if (!found && count < num_threads_created) {
            // Unsafe state detected (no thread could complete in this cycle)
            printf("[BANKER]: Unsafe state detected. Could not find a safe sequence.\n");
            return false;
        }
        cycle++;
    }

    // If all threads could finish, it's a safe state
    printf("[BANKER]: Safe state found. Sequence: <");
    for (int i = 0; i < num_threads_created; i++) {
        printf("T%d%s", safe_sequence[i], (i == num_threads_created - 1 ? "" : ", "));
    }
    printf(">\n");
    return true;
}

// Attempts to grant resources. Returns true if granted, false if blocked.
bool request_resources(tcb_t *thread, int request[NUM_RESOURCES]) {
    int thread_idx = thread->id - 1; 

    printf("[BANKER]: T%d requesting: A:%d, B:%d, C:%d. (Need: A:%d, B:%d, C:%d)\n",
           thread->id, request[0], request[1], request[2], Need[thread_idx][0], Need[thread_idx][1], Need[thread_idx][2]);

    // 1. Check if Request > Need (Invalid Request)
    for (int i = 0; i < NUM_RESOURCES; i++) {
        if (request[i] > Need[thread_idx][i]) {
            printf("[BANKER ERROR]: T%d requested more than its declared maximum need. Request Denied.\n", thread->id);
            return false; 
        }
    }

    // 2. Check if Request > Available (Must Wait)
    for (int i = 0; i < NUM_RESOURCES; i++) {
        if (request[i] > Available[i]) {
            printf("[BANKER]: T%d request denied (insufficient available resources). BLOCKED.\n", thread->id);
            thread->state = BLOCKED;
            return false; // Thread must wait (we skip the safety check as it's an immediate block)
        }
    }

    // 3. Banker's Algorithm Safety Check (Simulate the grant)
    printf("[BANKER]: Simulating grant to T%d...\n", thread->id);
    for (int i = 0; i < NUM_RESOURCES; i++) {
        Available[i] -= request[i];
        Allocation[thread_idx][i] += request[i];
        Need[thread_idx][i] -= request[i];
    }

    if (is_safe()) {
        printf("[BANKER]: Grant successful! System remains in a safe state.\n");
        return true; 
    } else {
        // Unsafe state detected! Rollback the simulation.
        printf("[BANKER]: Grant leads to UN-SAFE state. Rollback transaction. BLOCKED.\n");
        for (int i = 0; i < NUM_RESOURCES; i++) {
            Available[i] += request[i];
            Allocation[thread_idx][i] -= request[i];
            Need[thread_idx][i] += request[i];
        }
        thread->state = BLOCKED;
        return false; 
    }
}

// Releases all resources held by the thread.
void release_resources(tcb_t *thread) {
    int thread_idx = thread->id - 1;
    
    printf("[BANKER]: T%d releasing resources: A:%d, B:%d, C:%d\n", 
           thread->id, Allocation[thread_idx][0], Allocation[thread_idx][1], Allocation[thread_idx][2]);

    for (int i = 0; i < NUM_RESOURCES; i++) {
        Available[i] += Allocation[thread_idx][i];
        Allocation[thread_idx][i] = 0;
        // Need is fully satisfied (Max - Allocation), so Need[i] should be 0 now.
    }
    printf("[BANKER]: Resources released. New Available: A:%d, B:%d, C:%d\n", 
           Available[0], Available[1], Available[2]);

    // Optional: Check if releasing the resource unblocks any waiting thread (we skip this for simplicity in cooperative model)
}


// ----------------------------------------------------------------------
// ---------------------- THREAD MANAGEMENT FUNCTIONS ---------------------
// ----------------------------------------------------------------------

// Helper: Adds a TCB to the end of the Ready Queue linked list.
void add_to_ready_queue(tcb_t *thread) {
    if (ready_queue_head == NULL) {
        ready_queue_head = thread;
    } else {
        tcb_t *curr = ready_queue_head;
        while (curr->next != NULL) {
            curr = curr->next;
        }
        curr->next = thread;
    }
    thread->next = NULL; 
}

// Implements Priority Scheduling: finds and removes the highest priority thread (lowest number).
tcb_t* get_next_thread() {
    if (ready_queue_head == NULL) {
        return NULL;
    }

    tcb_t *curr = ready_queue_head;
    tcb_t *prev = NULL;
    tcb_t *highest_priority_thread = ready_queue_head;
    tcb_t *highest_priority_prev = NULL;

    // Find the TCB with the smallest 'priority' value
    while (curr != NULL) {
        if (curr->priority < highest_priority_thread->priority) {
            highest_priority_thread = curr;
            highest_priority_prev = prev;
        }
        prev = curr;
        curr = curr->next;
    }

    // Remove the chosen thread from the linked list
    if (highest_priority_prev == NULL) {
        ready_queue_head = highest_priority_thread->next;
    } else {
        highest_priority_prev->next = highest_priority_thread->next;
    }

    highest_priority_thread->next = NULL;
    return highest_priority_thread;
}


// The central scheduling function
void schedule() {
    tcb_t *next_thread = get_next_thread();
    tcb_t *prev_thread = running_thread; 

    if (next_thread == NULL) {
        printf("[Scheduler]: Ready Queue is now empty. Returning control to main loop.\n");
        setcontext(&main_context); 
        return;
    }

    running_thread = next_thread;
    running_thread->state = RUNNING;

    printf("[Scheduler]: Switching from ID %d to ID %d (Priority %d).\n", 
           (prev_thread == NULL ? 0 : prev_thread->id), running_thread->id, running_thread->priority);

    // If prev_thread is NULL (from thread_exit), use setcontext (initial jump).
    if (prev_thread == NULL || prev_thread->state == TERMINATED || prev_thread->state == BLOCKED) {
         setcontext(&running_thread->context);
    }
    // If coming from main/dispatch_loop, use the global main_context.
    else if (prev_thread->id == 0) {
        swapcontext(&main_context, &running_thread->context);
    } 
    // If coming from a user thread (yielding), save its context.
    else {
        swapcontext(&prev_thread->context, &running_thread->context);
    }
}


// Function called by a running thread to voluntarily give up the CPU.
void thread_yield() {
    if (ready_queue_head == NULL) {
        return; 
    }

    running_thread->state = READY;
    add_to_ready_queue(running_thread);

    printf("[Scheduler]: Thread ID %d yielding. State set to READY.\n", running_thread->id);

    schedule();
}

// Handles the cleanup of a finished thread.
void thread_exit() {
    printf("[Thread ID %d]: **Thread Finished Execution.**\n", running_thread->id);
    running_thread->state = TERMINATED;
    
    release_resources(running_thread); // Release resources before exiting!

    running_thread = NULL; 

    schedule();
}

// Creates a new thread, sets up its context, and adds it to the Ready Queue.
tcb_t* thread_create(void (*function)(void), int priority, int max_resources[NUM_RESOURCES]) {
    if (next_thread_id >= MAX_THREADS) {
        fprintf(stderr, "Error: Maximum thread limit reached (%d)\n", MAX_THREADS);
        return NULL;
    }
    
    tcb_t *new_thread = (tcb_t *)malloc(sizeof(tcb_t));
    if (!new_thread) { perror("malloc TCB"); exit(1); }

    char *stack = (char *)malloc(STACK_SIZE);
    if (!stack) { perror("malloc stack"); free(new_thread); exit(1); }

    int thread_idx = next_thread_id; // Thread ID 1 -> Index 0

    new_thread->id = next_thread_id++;
    new_thread->stack = stack;
    new_thread->state = READY;
    new_thread->priority = priority;
    
    // Initialize Banker's matrices for this thread
    for (int i = 0; i < NUM_RESOURCES; i++) {
        Max[thread_idx - 1][i] = max_resources[i];
        Allocation[thread_idx - 1][i] = 0;
        Need[thread_idx - 1][i] = max_resources[i];
    }
    num_threads_created = thread_idx; // Update the count of threads

    if (getcontext(&new_thread->context) == -1) {
        perror("getcontext new thread");
        free(new_thread->stack); free(new_thread); exit(1);
    }
    
    new_thread->context.uc_stack.ss_sp = stack;
    new_thread->context.uc_stack.ss_size = STACK_SIZE;
    new_thread->context.uc_link = &main_context; 

    makecontext(&new_thread->context, (void (*)())function, 0);

    add_to_ready_queue(new_thread);
    
    printf("Created Thread ID %d (P%d). Max Need: A:%d, B:%d, C:%d. State: READY.\n", 
           new_thread->id, new_thread->priority, max_resources[0], max_resources[1], max_resources[2]);
    return new_thread;
}


// ----------------------------------------------------------------------
// ------------------------- THREAD EXECUTION TASKS -----------------------
// ----------------------------------------------------------------------

void task_t1(void) {
    int thread_idx = running_thread->id - 1;
    printf("\n--> [Task T1 (P1)]: STARTING. Current Allocation: A:%d, B:%d, C:%d.\n", 
           Allocation[thread_idx][0], Allocation[thread_idx][1], Allocation[thread_idx][2]);

    // Request 1: Get A
    int req1[NUM_RESOURCES] = {1, 0, 0};
    if (!request_resources(running_thread, req1)) { thread_yield(); }
    
    if (running_thread->state != BLOCKED) {
        printf("  T1 (P1): Acquired Resource A. Moving to step 2.\n");
        thread_yield();

        // Request 2: Get B
        int req2[NUM_RESOURCES] = {0, 1, 0};
        if (!request_resources(running_thread, req2)) { thread_yield(); }
    }
    
    if (running_thread->state != BLOCKED) {
        printf("  T1 (P1): Acquired Resource B. Critical work complete.\n");
        thread_yield();
    }
    
    thread_exit(); 
}

void task_t2(void) {
    int thread_idx = running_thread->id - 1;
    printf("\n--> [Task T2 (P5)]: STARTING. Current Allocation: A:%d, B:%d, C:%d.\n", 
           Allocation[thread_idx][0], Allocation[thread_idx][1], Allocation[thread_idx][2]);

    // Request 1: Get C
    int req1[NUM_RESOURCES] = {0, 0, 1};
    if (!request_resources(running_thread, req1)) { thread_yield(); }
    
    if (running_thread->state != BLOCKED) {
        printf("  T2 (P5): Acquired Resource C. Moving to step 2.\n");
        thread_yield();

        // Request 2: Get A
        int req2[NUM_RESOURCES] = {1, 0, 0};
        if (!request_resources(running_thread, req2)) { thread_yield(); }
    }
    
    if (running_thread->state != BLOCKED) {
        printf("  T2 (P5): Acquired Resource A. Critical work complete.\n");
        thread_yield();
    }
    
    thread_exit(); 
}

void task_t3(void) {
    int thread_idx = running_thread->id - 1;
    printf("\n--> [Task T3 (P1)]: STARTING. Current Allocation: A:%d, B:%d, C:%d.\n", 
           Allocation[thread_idx][0], Allocation[thread_idx][1], Allocation[thread_idx][2]);

    // Request 1: Get B
    int req1[NUM_RESOURCES] = {0, 1, 0};
    if (!request_resources(running_thread, req1)) { thread_yield(); }
    
    if (running_thread->state != BLOCKED) {
        printf("  T3 (P1): Acquired Resource B. Moving to step 2.\n");
        thread_yield();

        // Request 2: Get C
        int req2[NUM_RESOURCES] = {0, 0, 1};
        if (!request_resources(running_thread, req2)) { thread_yield(); }
    }
    
    if (running_thread->state != BLOCKED) {
        printf("  T3 (P1): Acquired Resource C. Critical work complete.\n");
        thread_yield();
    }
    
    thread_exit(); 
}

// ----------------------------------------------------------------------
// -------------------------- MAIN (OS LOADER) --------------------------
// ----------------------------------------------------------------------

void dispatch_loop() {
    printf("\n[Dispatch Loop]: Starting execution dispatch.\n");
    
    while (ready_queue_head != NULL || (running_thread != NULL && running_thread->id != 0)) {
        printf("\n[Main Loop]: Dispatching next thread...\n");
        schedule();
    }
    printf("\n[Main Loop]: All user threads have finished execution. Shutting down.\n");
}


int main() {
    printf("OS Simulator Booting Up...\n");
    
    // 1. Setup the TCB for the 'main' thread (ID 0)
    tcb_t main_tcb;
    running_thread = &main_tcb; 
    getcontext(&running_thread->context);
    running_thread->id = 0; 
    running_thread->state = RUNNING; 

    // 2. Initialize the Global Resource Pool (Banker's Algorithm)
    // Total Resources: A=2, B=2, C=2
    Available[0] = 2; // Resource A
    Available[1] = 2; // Resource B
    Available[2] = 2; // Resource C
    printf("Resource Manager Initialized. Total Available Resources: A:%d, B:%d, C:%d\n", 
           Available[0], Available[1], Available[2]);


    printf("--- Creating User Threads ---\n");
    
    // Thread 1 (T1) Max Need: A=1, B=1, C=0 (P1)
    int max_t1[NUM_RESOURCES] = {1, 1, 0}; 
    thread_create(task_t1, 1, max_t1);  

    // Thread 2 (T2) Max Need: A=1, B=0, C=1 (P5)
    int max_t2[NUM_RESOURCES] = {1, 0, 1}; 
    thread_create(task_t2, 5, max_t2);  

    // Thread 3 (T3) Max Need: A=0, B=1, C=1 (P1)
    int max_t3[NUM_RESOURCES] = {0, 1, 1}; 
    thread_create(task_t3, 1, max_t3);  
    
    printf("-----------------------------------------------------------\n");
    
    getcontext(&main_context); 

    // 3. Start the Scheduling Loop
    dispatch_loop(); 
    
    return 0;
}
