/**
 * @file te_32r_list.h
 * @brief 通用双向链表 / Generic doubly-linked list
 *
 * FreeRTOS 风格：节点内嵌在对象中，钩子回指拥有者
 * / FreeRTOS style: nodes embedded in objects, back-pointer to owner
 *
 * 三条内核链表复用同一套操作 / Three kernel list types reuse the same operations:
 *   就绪链 — 双向循环链，FIFO 尾插/头摘 / Ready: circular, FIFO tail-insert/head-remove
 *   延时链 — 按 wake_tick 升序插入，扫描可早退 / Delayed: ascending wake_tick, early-exit scan
 *   等待链 — 按 prio 降序插入，取头即最高优先级 / Wait: descending prio, head = highest
 */
#ifndef __TE_32R_LIST_H__
#define __TE_32R_LIST_H__

#include <stdint.h>

typedef struct __te_32r_thread TE_32R_Thread_t;

/**
 * @brief 链表节点（内嵌在 TCB 中）/ List node (embedded in TCB)
 *
 * TCB 内嵌两个节点：state_node（就绪/延时）和 event_node（等待链）
 * / TCB embeds two nodes: state_node (ready/delayed) and event_node (wait)
 */
typedef struct te_32r_list_node {
    struct te_32r_list_node *prev;        /**< 双向前驱 / Previous */
    struct te_32r_list_node *next;        /**< 双向后继 / Next */
    TE_32R_Thread_t *owner;              /**< 钩子：指向拥有此节点的 TCB / Back-pointer to owning TCB */
} te_32r_list_node_t;

/**
 * @brief 链表头 / List head
 *
 * head = NULL 表示空链 / head = NULL means empty list
 */
typedef struct {
    te_32r_list_node_t *head;             /**< 链头节点 / Head node */
    uint8_t count;                        /**< 节点计数 / Node count */
} te_32r_list_t;

/** @brief 初始化链表头 / Initialize list head */
void te_32r_list_init(te_32r_list_t *list);

/** @brief 初始化节点（设置 owner，断开链接）/ Initialize node (set owner, unlink) */
void te_32r_list_node_init(te_32r_list_node_t *node, TE_32R_Thread_t *owner);

/** @brief 就绪链：循环链尾插（FIFO）/ Ready list: circular tail insert (FIFO) */
void te_32r_list_insert_tail(te_32r_list_t *list, te_32r_list_node_t *node);

/** @brief 就绪链：循环链头摘，返回摘下的节点 / Ready list: circular head remove */
te_32r_list_node_t *te_32r_list_remove_head(te_32r_list_t *list);

/** @brief 延时链：按 wake_tick 升序插入 / Delayed list: insert by ascending wake_tick */
void te_32r_list_insert_by_wake(te_32r_list_t *list, te_32r_list_node_t *node);

/** @brief 等待链：按 prio 降序插入 / Wait list: insert by descending prio */
void te_32r_list_insert_by_prio(te_32r_list_t *list, te_32r_list_node_t *node);

/** @brief 双向链 O(1) 摘除指定节点 / O(1) removal of specified node */
void te_32r_list_remove(te_32r_list_t *list, te_32r_list_node_t *node);

/** @brief 取链头节点（不摘除）/ Peek at head node without removal */
te_32r_list_node_t *te_32r_list_peek(te_32r_list_t *list);

#endif /* __TE_32R_LIST_H__ */
