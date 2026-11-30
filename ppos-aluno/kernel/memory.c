// PingPongOS - PingPong Operating System

// Este arquivo PODE/DEVE ser alterado.

// GRR20211782 Fabio Naconeczny da Silva

// Alocador básico de memória heap.

#include "ctx.h"
#include "pplibc.h" // NULL e printk
#include "tcb.h"    // preempt_lock

// tamanho total da heap: 64 MB
#define HEAP_SIZE (64*1024*1024)

// número máximo de descritores de bloco
#define MAX_BLOCKS (64*1024)

// indica ausência de vizinho/descritor
#define NONE -1

typedef struct mem_block_t
{
    char *start;                       // endereço inicial do bloco na heap
    int size;                          // tamanho do bloco, em bytes
    enum {UNUSED, FREE, USED} status;  // UNUSED: descritor vago
    int prev;                          // descritor do vizinho à esquerda
    int next;                          // descritor do vizinho à direita
} mem_block_t;

static char heap[HEAP_SIZE] __attribute__((aligned(16)));

static mem_block_t blocks[MAX_BLOCKS];

// descritor do bloco no início da heap
static int first_block;

static int new_descriptor()
{
    for (int desc = 0; desc < MAX_BLOCKS; desc++)
        if (blocks[desc].status == UNUSED)
            return desc;
    return NONE;
}

static void absorb_right(int block)
{
    int right = blocks[block].next;

    blocks[block].size += blocks[right].size;
    blocks[block].next = blocks[right].next;
    if (blocks[right].next != NONE)
        blocks[blocks[right].next].prev = block;

    blocks[right].status = UNUSED;
}

static void absorb_left(int block)
{
    int left = blocks[block].prev;

    blocks[block].start = blocks[left].start;
    blocks[block].size += blocks[left].size;
    blocks[block].prev = blocks[left].prev;
    if (blocks[left].prev != NONE)
        blocks[blocks[left].prev].next = block;
    else
        first_block = block;

    blocks[left].status = UNUSED;
}

// junta o bloco livre com seus vizinhos livres, recursivamente
static void merge(int block)
{
    int right = blocks[block].next;
    if (right != NONE && blocks[right].status == FREE)
    {
        absorb_right(block);
        merge(block);
        return;
    }

    int left = blocks[block].prev;
    if (left != NONE && blocks[left].status == FREE)
    {
        absorb_left(block);
        merge(block);
    }
}

void mem_init()
{
    for (int desc = 0; desc < MAX_BLOCKS; desc++)
        blocks[desc].status = UNUSED;

    first_block = 0;
    blocks[0].start = heap;
    blocks[0].size = HEAP_SIZE;
    blocks[0].status = FREE;
    blocks[0].prev = NONE;
    blocks[0].next = NONE;
}

void mem_term()
{

}

int mem_size()
{
    return HEAP_SIZE;
}

int mem_avail()
{
    int old_lock = preempt_lock;
    preempt_lock = 1;

    int avail = 0;
    for (int block = first_block; block != NONE; block = blocks[block].next)
        if (blocks[block].status == FREE)
            avail += blocks[block].size;

    preempt_lock = old_lock;
    return avail;
}

void *mem_alloc(int size)
{
    if (size <= 0 || size > HEAP_SIZE)
        return NULL;

    // arredonda para múltiplo de 16 (mínimo 16)
    size = ((size - 1) | 0x00000F) + 1;

    int old_lock = preempt_lock;
    preempt_lock = 1;

    // first-fit
    int block = first_block;
    while (block != NONE && (blocks[block].status != FREE || blocks[block].size < size))
        block = blocks[block].next;

    if (block == NONE)
    {
        preempt_lock = old_lock;
        return NULL;
    }

    // o pedido fica no início do bloco e o resto vira um bloco livre à direita
    if (blocks[block].size > size)
    {
        int rest = new_descriptor();
        if (rest == NONE)
        {
            preempt_lock = old_lock;
            return NULL;
        }

        blocks[rest].start = blocks[block].start + size;
        blocks[rest].size = blocks[block].size - size;
        blocks[rest].status = FREE;
        blocks[rest].prev = block;
        blocks[rest].next = blocks[block].next;
        if (blocks[block].next != NONE)
            blocks[blocks[block].next].prev = rest;

        blocks[block].next = rest;
        blocks[block].size = size;
    }

    blocks[block].status = USED;
    preempt_lock = old_lock;

    return blocks[block].start;
}

int mem_free(void *addr)
{
    if (addr == NULL)
        return ERROR;

    int old_lock = preempt_lock;
    preempt_lock = 1;

    int block = first_block;
    while (block != NONE && blocks[block].start != (char *)addr)
        block = blocks[block].next;

    if (block == NONE || blocks[block].status != USED)
    {
        preempt_lock = old_lock;
        return ERROR;
    }

    blocks[block].status = FREE;
    merge(block);

    preempt_lock = old_lock;
    return NOERROR;
}

void mem_report()
{
    int old_lock = preempt_lock;
    preempt_lock = 1;

    int used_bytes = 0, used_blocks = 0;
    int free_bytes = 0, free_blocks = 0;
    int last_block = first_block;

    for (int block = first_block; block != NONE; block = blocks[block].next)
    {
        if (blocks[block].status == USED)
        {
            used_bytes += blocks[block].size;
            used_blocks++;
        }
        else
        {
            free_bytes += blocks[block].size;
            free_blocks++;
        }
        last_block = block;
    }

    printk("heap: %d KB allocated (%d blocks), %d KB free (%d blocks)\n",
           used_bytes / 1024, used_blocks, free_bytes / 1024, free_blocks);

    // os vizinhos são exibidos de forma circular
    for (int block = first_block; block != NONE; block = blocks[block].next)
    {
        int prev = (blocks[block].prev == NONE) ? last_block : blocks[block].prev;
        int next = (blocks[block].next == NONE) ? first_block : blocks[block].next;
        char *start = blocks[block].start;

        printk("heap: block %5d: %p - %p %s prev %5d next %5d size %d\n",
               block, start, start + blocks[block].size - 1,
               (blocks[block].status == USED) ? "aloc" : "FREE",
               prev, next, blocks[block].size);
    }

    preempt_lock = old_lock;
}
