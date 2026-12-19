/**
 * @file te_32r_msgq.c
 * @brief 消息队列操作 / Message queue operations
 *
 * 拷贝语义，一队一主 / Copy semantics, one queue per thread
 * 调用者必须已持有临界区（reset 除外）/ Caller must hold critical section (except reset)
 */
#include "te_32r_internal.h"

#if TE_32R_USE_MSGQ

/** @brief 复位消息队列 / Reset message queue */
void te_32r_msgq_reset(TE_32R_Queue_t *q)
{
    uint8_t i;
    q->head = 0u;
    q->tail = 0u;
    q->count = 0u;
    for (i = 0u; i < TASK_MSG_QUEUE_SIZE; i++) {
        q->len[i] = 0u;
    }
}

/**
 * @brief 写入一条消息（拷贝语义）/ Enqueue message (copy semantics)
 * @param q     队列 / Queue
 * @param data  消息数据 / Message data
 * @param len   消息长度 / Message length
 * @return 1 成功 / success, 0 队满或超长 / full or too long
 */
uint8_t te_32r_msgq_enqueue(TE_32R_Queue_t *q, const void *data, uint16_t len)
{
    if (len > TASK_MSG_DATA_SIZE) return 0u;
    if (q->count >= TASK_MSG_QUEUE_SIZE) return 0u;
    memcpy(q->buffer[q->tail], data, len);
    q->len[q->tail] = (uint8_t)len;
    q->tail = (uint8_t)((q->tail + 1u) % TASK_MSG_QUEUE_SIZE);
    q->count++;
    return 1u;
}

/**
 * @brief 读取一条消息 / Dequeue message
 * @param q     队列 / Queue
 * @param data  缓冲区 / Buffer
 * @param len   入参=缓冲区大小，出参=实际拷贝字节数 / in=buffer size, out=actual bytes copied
 * @return 1 成功 / success, 0 队空 / empty
 */
uint8_t te_32r_msgq_dequeue(TE_32R_Queue_t *q, void *data, uint16_t *len)
{
    uint16_t msg_len, copy_len;
    if (q->count == 0u) return 0u;
    msg_len = q->len[q->head];
    copy_len = (*len < msg_len) ? *len : msg_len;
    memcpy(data, q->buffer[q->head], copy_len);
    *len = copy_len;
    q->head = (uint8_t)((q->head + 1u) % TASK_MSG_QUEUE_SIZE);
    q->count--;
    return 1u;
}

#endif /* TE_32R_USE_MSGQ */
