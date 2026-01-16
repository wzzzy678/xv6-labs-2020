// Physical memory allocator, for user processes,
// kernel stacks, page-table pages,
// and pipe buffers. Allocates whole 4096-byte pages.

#include "types.h"
#include "param.h"
#include "memlayout.h"
#include "spinlock.h"
#include "riscv.h"
#include "defs.h"

void freerange(void *pa_start, void *pa_end);

extern char end[]; // first address after kernel.
                   // defined by kernel.ld.

struct run {
  struct run *next;
};

/* struct {
  struct spinlock lock;
  struct run *freelist;
} kmem; */

struct {
  struct spinlock lock;
  struct run *freelist;
} kmem[NCPU];

char* keme_lock_names[] = {
  "keme_cpu_0",
  "keme_cpu_1",
  "keme_cpu_2",
  "keme_cpu_3",
  "keme_cpu_4",
  "keme_cpu_5",
  "keme_cpu_6",
};

void
kinit()
{
  for(int i=0;i<NCPU;i++){
    initlock(&kmem[i].lock, "kmem");
  }
  freerange(end, (void*)PHYSTOP);
}

void
freerange(void *pa_start, void *pa_end)
{
  char *p;
  p = (char*)PGROUNDUP((uint64)pa_start);
  for(; p + PGSIZE <= (char*)pa_end; p += PGSIZE)
    kfree(p);
}

// Free the page of physical memory pointed at by v,
// which normally should have been returned by a
// call to kalloc().  (The exception is when
// initializing the allocator; see kinit above.)
void
kfree(void *pa)
{
  struct run *r;

  //验证物理页是否符合规定
  if(((uint64)pa % PGSIZE) != 0 || (char*)pa < end || (uint64)pa >= PHYSTOP)
    panic("kfree");

  // Fill with junk to catch dangling refs.
  memset(pa, 1, PGSIZE);

  //获取要释放的物理页
  r = (struct run*)pa;

  push_off();  //获取cpu编号，中断关闭时调用cpuid才是安全的
    //获取cpu编号
  int cpu = cpuid();

  acquire(&kmem[cpu].lock);
  //将要释放的物理页指向表头
  r->next = kmem[cpu].freelist;
  //更新表头
  kmem[cpu].freelist = r;
  release(&kmem[cpu].lock);

  pop_off();  //重新打开中断
}

// Allocate one 4096-byte page of physical memory.
// Returns a pointer that the kernel can use.
// Returns 0 if the memory cannot be allocated.
void *
kalloc(void)
{
  struct run *r;
   push_off();  //获取cpu编号，中断关闭时调用cpuid才是安全的  
  int cpu = cpuid();
  
  acquire(&kmem[cpu].lock);

  //如果当前cpu没有freelist时，去其他cpu偷内存
  if(!kmem[cpu].freelist){
    int steal_left = 64;    //指定偷64个内存页

    for(int i=0;i<NCPU;++i){
      if(i==cpu)
      continue;    //跳过当前cpu

      acquire(&kmem[cpu].lock);

      //如果想要偷页的cpu也没freelist,就释放锁跳过
      if(!kmem[cpu].freelist){
          release(&kmem[cpu].lock);
          continue;
      } 

      struct run *rr = kmem[i].freelist;
      //此过程从cpu[i]分配了64个页给当前cpu 
      while(rr&&steal_left){
        kmem[i].freelist = rr->next;
        rr->next = kmem[cpu].freelist;
        kmem[cpu].freelist = rr;
        rr = kmem[i].freelist;
        steal_left--;
      }

      release(&kmem[i].lock);

      if(steal_left == 0)   //偷到指定页数后退出循环
          break;

    }

  }

  //如果自己本身的cpu有空闲页
  //从表头获取物理页
  r = kmem[cpu].freelist;
  //如果有，更新表头为下一页
  if(r)
    kmem[cpu].freelist = r->next;
  release(&kmem[cpu].lock);

  pop_off();  //重新打开中断

  if(r)
    memset((char*)r, 5, PGSIZE); // fill with junk
  return (void*)r;
}
