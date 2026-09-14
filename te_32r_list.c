/**
 * @file te_32r_list.c
 * @brief 通用双向链表操作实现 / Generic doubly-linked list implementation
 */
#include "te_32r_list.h"
#include "te_32r_internal.h"

/** @brief 初始化链表头 / Initialize list head */
void te_32r_list_init(te_32r_list_t *list)
{
    list->head = NULL;
    list->count = 0u;
}

/** @brief 初始化节点（设置 owner，断开链接）/ Initialize node (set owner, unlink) */
void te_32r_list_node_init(te_32r_list_node_t *node, TE_32R_Thread_t *owner)
{
    node->prev = NULL;
    node->next = NULL;
    node->owner = owner;
}

/**
 * @brief 就绪链循环链尾插（FIFO）/ Ready list circular tail insert (FIFO)
 *
 * 空链：node 自环；非空：插在 head 之前（即 tail 之后）
 * / Empty: node self-loops; non-empty: insert before head (after tail)
 */
void te_32r_list_insert_tail(te_32r_list_t *list, te_32r_list_node_t *node)
{
    if (list->head == NULL) {
        node->next = node;
        node->prev = node;
        list->head = node;
    } else {
        te_32r_list_node_t *tail = list->head->prev;
        tail->next = node;
        node->prev = tail;
        node->next = list->head;
        list->head->prev = node;
    }
    list->count++;
}

/**
 * @brief 就绪链循环链头摘 / Ready list circular head remove
 *
 * 摘除 head，返回摘下的节点；仅一个元素时链清空
 * / Remove head, return it; list cleared if single element
 */
te_32r_list_node_t *te_32r_list_remove_head(te_32r_list_t *list)
{
    te_32r_list_node_t *node = list->head;
    if (node == NULL) return NULL;

    if (node->next == NULL || node->next == node) {
        list->head = NULL;
    } else {
        te_32r_list_node_t *new_head = node->next;
        te_32r_list_node_t *tail = node->prev;
        new_head->prev = tail;
        tail->next = new_head;
        list->head = new_head;
    }
    node->next = NULL;
    node->prev = NULL;
    list->count--;
    return node;
}

/**
 * @brief 延时链按 wake_tick 升序插入 / Delayed list insert by ascending wake_tick
 *
 * 遇到第一个 wake_tick > 本节点的位置即插入；扫描可早退
 * / Insert before first node with greater wake_tick; scan supports early exit
 */
void te_32r_list_insert_by_wake(te_32r_list_t *list, te_32r_list_node_t *node)
{
    if (list->head == NULL) {
        node->next = NULL;
        node->prev = NULL;
        list->head = node;
    } else {
        te_32r_list_node_t *cur = list->head;
        te_32r_list_node_t *prev = NULL;
        while (cur != NULL) {
            if (cur->owner->wake_tick > node->owner->wake_tick) {
                break;
            }
            prev = cur;
            cur = cur->next;
        }
        if (prev == NULL) {
            node->next = list->head;
            node->prev = NULL;
            list->head->prev = node;
            list->head = node;
        } else if (cur == NULL) {
            prev->next = node;
            node->prev = prev;
            node->next = NULL;
        } else {
            prev->next = node;
            node->prev = prev;
            node->next = cur;
            cur->prev = node;
        }
    }
    list->count++;
}

/**
 * @brief 等待链按 prio 降序插入 / Wait list insert by descending prio
 *
 * 链头始终是最高优先级 / Head is always the highest priority
 */
void te_32r_list_insert_by_prio(te_32r_list_t *list, te_32r_list_node_t *node)
{
    if (list->head == NULL) {
        node->next = NULL;
        node->prev = NULL;
        list->head = node;
    } else {
        te_32r_list_node_t *cur = list->head;
        te_32r_list_node_t *prev = NULL;
        while (cur != NULL) {
            if (cur->owner->prio < node->owner->prio) {
                break;
            }
            prev = cur;
            cur = cur->next;
        }
        if (prev == NULL) {
            node->next = list->head;
            node->prev = NULL;
            list->head->prev = node;
            list->head = node;
        } else if (cur == NULL) {
            prev->next = node;
            node->prev = prev;
            node->next = NULL;
        } else {
            prev->next = node;
            node->prev = prev;
            node->next = cur;
            cur->prev = node;
        }
    }
    list->count++;
}

/** @brief 双向链 O(1) 摘除指定节点 / O(1) removal of specified node */
void te_32r_list_remove(te_32r_list_t *list, te_32r_list_node_t *node)
{
    if (node == list->head) {
        if (node->next == node) {
            list->head = NULL;
        } else {
            list->head = node->next;
        }
    }
    if (node->prev != NULL) {
        node->prev->next = node->next;
    }
    if (node->next != NULL) {
        node->next->prev = node->prev;
    }
    node->next = NULL;
    node->prev = NULL;
    list->count--;
}

/** @brief 取链头节点（不摘除）/ Peek at head node without removal */
te_32r_list_node_t *te_32r_list_peek(te_32r_list_t *list)
{
    return list->head;
}
