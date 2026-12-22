/*
 * CLST interface: exposes lx_cluster cross-board compute & peer discovery to
 * PAPP applications. Automatically holds Wi-Fi for the app's run when remote
 * execution is requested and falls back locally when standalone.
 */
#include "lx_services.h"
#include "lx_cluster.h"

#include <string.h>

static void copy_node(papp_cluster_node_t *dst, const lx_cluster_node_t *src)
{
    memset(dst, 0, sizeof(*dst));
    dst->node_id     = src->node_id;
    dst->ip_be       = src->ip_be;
    dst->tcp_port    = src->tcp_port;
    dst->cpu_mhz     = src->cpu_mhz;
    dst->cores       = src->cores;
    dst->active_jobs = src->active_jobs;
    dst->is_self     = src->is_self;
    dst->caps        = src->caps;
    dst->free_ram_kb = src->free_ram_kb;
    dst->jobs_done   = src->jobs_done;
    dst->last_rtt_us = src->last_rtt_us;
    memcpy(dst->arch,  src->arch,  sizeof(dst->arch));
    memcpy(dst->board, src->board, sizeof(dst->board));
    memcpy(dst->name,  src->name,  sizeof(dst->name));
}

static int clst_self_info(papp_cluster_node_t *out)
{
    if (!out) return PAPP_E_ARG;
    SVC_ENTER();
    lx_cluster_node_t n;
    lx_cluster_self(&n);
    copy_node(out, &n);
    SVC_LEAVE();
    return PAPP_E_OK;
}

static int clst_peer_count(void)
{
    SVC_ENTER();
    lx_svc_net_hold();
    int n = lx_cluster_peer_count();
    SVC_LEAVE();
    return n;
}

static int clst_get_peer(int index, papp_cluster_node_t *out)
{
    if (!out || index < 0 || index >= LX_CLUSTER_MAX_PEERS) return PAPP_E_ARG;
    SVC_ENTER();
    lx_svc_net_hold();
    lx_cluster_node_t peers[LX_CLUSTER_MAX_PEERS];
    int n = lx_cluster_get_peers(peers, LX_CLUSTER_MAX_PEERS);
    int rc = PAPP_E_NOT_FOUND;
    if (index < n) {
        copy_node(out, &peers[index]);
        rc = PAPP_E_OK;
    }
    SVC_LEAVE();
    return rc;
}

static int clst_exec(uint16_t kernel,
                     const void *in, size_t in_len,
                     void *out, size_t out_cap, size_t *out_len,
                     uint32_t target_node_id, uint32_t flags,
                     papp_cluster_stat_t *stat)
{
    if (!out_len) return PAPP_E_ARG;
    SVC_ENTER();
    if (!(flags & PAPP_CLST_F_LOCAL_ONLY)) lx_svc_net_hold();
    lx_cluster_stat_t st = { 0 };
    esp_err_t err = lx_cluster_exec(kernel, in, in_len, out, out_cap, out_len,
                                    target_node_id, flags, &st);
    if (stat) {
        stat->node_id  = st.node_id;
        stat->exec_us  = st.exec_us;
        stat->total_us = st.total_us;
        stat->remote   = st.remote;
    }
    SVC_LEAVE();
    if (err == ESP_OK) return PAPP_E_OK;
    if (err == ESP_ERR_NOT_FOUND) return PAPP_E_NOT_FOUND;
    if (err == ESP_ERR_TIMEOUT) return PAPP_E_TIMEOUT;
    if (err == ESP_ERR_INVALID_SIZE) return PAPP_E_ARG;
    return PAPP_E_IO;
}

const papp_if_clst_t lx_if_clst = {
    .hdr        = { PAPP_IF_CLST, PAPP_IF_CLST_VER, sizeof(papp_if_clst_t) },
    .self_info  = clst_self_info,
    .peer_count = clst_peer_count,
    .get_peer   = clst_get_peer,
    .exec       = clst_exec,
};
