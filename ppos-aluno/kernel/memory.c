// PingPongOS - PingPong Operating System

// Este arquivo PODE/DEVE ser alterado.

// GRR20211782 Fabio Naconeczny da Silva

// Alocador básico de memória heap.

#include "ctx.h"
#include "pplibc.h" // NULL e printk
#include "tcb.h"    // preempt_lock

// tamanho total da heap: 64 MB
#define HEAP_SIZE (64*1024*1024)

#define HEADER_SIZE ((int) sizeof(mem_block_t))

typedef struct mem_block_t
{
    int size;                  // tamanho da área do usuário, em bytes
    enum {FREE, USED} status;  // status do bloco
    struct mem_block_t *prev;  // bloco anterior na heap (NULL se primeiro)
    struct mem_block_t *next;  // próximo bloco na heap (NULL se último)
} __attribute__((aligned(16))) mem_block_t;

// área de memória da heap (alinhada em 16 bytes)
static char heap[HEAP_SIZE] __attribute__((aligned(16)));

// primeiro bloco da heap
static mem_block_t *first_block;

void mem_init()
{
    // inicialmente há um único bloco livre ocupando toda a heap
    first_block = (mem_block_t *) heap;
    first_block->size = HEAP_SIZE - sizeof(mem_block_t);
    first_block->status = FREE;
    first_block->prev = NULL;
    first_block->next = NULL;
}

void mem_term()
{
    first_block = NULL;
}

int mem_size()
{
    if (sizeof(heap) == HEAP_SIZE){
        return HEAP_SIZE;
    }
    else{
        return ERROR;
    }
}

int mem_avail()
{
    int old_lock = preempt_lock;
    preempt_lock = 1;

    // soma a área do usuário de todos os blocos livres
    int avail = 0;
    for (mem_block_t *block = first_block; block != NULL; block = block->next)
        if (block->status == FREE)
            avail += block->size;

    preempt_lock = old_lock;
    return avail;
}

void *mem_alloc(int size)
{
    if (size <= 0 || size > HEAP_SIZE)
        return NULL;

    // arredonda o tamanho para múltiplo de 16 (mínimo 16)
    size = ((size - 1) | 0x00000F) + 1;

    int old_lock = preempt_lock;
    preempt_lock = 1;

    // first-fit: procura o primeiro bloco livre grande o suficiente
    mem_block_t *current = first_block;
    while (current != NULL && (current->status != FREE || current->size < size))
        current = current->next;

    // nenhum bloco livre comporta o pedido
    if (current == NULL)
    {
        preempt_lock = old_lock;
        return NULL;
    }

    // divide o bloco se couber um cabeçalho + 16 bytes na sobra
    if (current->size >= size + HEADER_SIZE + 16)
    {
        mem_block_t *new_block = (mem_block_t *)((char *)current + HEADER_SIZE + size);
        new_block->size = current->size - size - HEADER_SIZE;
        new_block->status = FREE;
        new_block->prev = current;
        new_block->next = current->next;
        if (current->next != NULL)
            current->next->prev = new_block;
        current->next = new_block;
        current->size = size;
    }

    current->status = USED;
    preempt_lock = old_lock;

    return (void *)((char *)current + HEADER_SIZE);
}

int mem_free(void *addr)
{
    if (addr == NULL)
        return ERROR;

    int old_lock = preempt_lock;
    preempt_lock = 1;

    // procura o bloco cuja área do usuário começa em addr
    mem_block_t *current = first_block;
    while (current != NULL && (char *)current + HEADER_SIZE != (char *)addr)
        current = current->next;

    // endereço não corresponde a nenhum bloco, ou o bloco já está livre
    if (current == NULL || current->status == FREE)
    {
        preempt_lock = old_lock;
        return ERROR;
    }

    current->status = FREE;

    // junta com o vizinho da direita, se ele estiver livre
    mem_block_t *next = current->next;
    if (next != NULL && next->status == FREE)
    {
        current->size = current->size + HEADER_SIZE + next->size;
        current->next = next->next;
        if (next->next != NULL)
            next->next->prev = current;
    }

    // junta com o vizinho da esquerda, se ele estiver livre
    mem_block_t *prev = current->prev;
    if (prev != NULL && prev->status == FREE)
    {
        prev->size = prev->size + HEADER_SIZE + current->size;
        prev->next = current->next;
        if (current->next != NULL)
            current->next->prev = prev;
    }

    preempt_lock = old_lock;
    return NOERROR;
}

void mem_report()
{
    int old_lock = preempt_lock;
    preempt_lock = 1;

    // totais de memória alocada e livre
    int used_bytes = 0, used_blocks = 0;
    int free_bytes = 0, free_blocks = 0;
    int nblocks = 0;
    for (mem_block_t *block = first_block; block != NULL; block = block->next)
    {
        if (block->status == USED)
        {
            used_bytes += block->size;
            used_blocks++;
        }
        else
        {
            free_bytes += block->size;
            free_blocks++;
        }
        nblocks++;
    }

    printk("heap: %d KB allocated (%d blocks), %d KB free (%d blocks)\n",
           used_bytes / 1024, used_blocks, free_bytes / 1024, free_blocks);

    int i = 0;
    for (mem_block_t *block = first_block; block != NULL; block = block->next, i++)
    {
        // endereço inicial da área do usuário
        char *start = (char *)block + HEADER_SIZE;
        int prev = (i == 0) ? nblocks - 1 : i - 1;
        int next = (i == nblocks - 1) ? 0 : i + 1;

        printk("heap: block %5d: %p - %p %s prev %5d next %5d size %d\n",
               i, start, start + block->size - 1,
               (block->status == USED) ? "aloc" : "FREE",
               prev, next, block->size);
    }

    preempt_lock = old_lock;
}


