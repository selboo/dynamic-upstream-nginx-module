
/*
 * Copyright (C) Yichun Zhang (agentzh)
 */


#ifndef DDEBUG
#define DDEBUG 0
#endif
#include "ddebug.h"


#include <ngx_core.h>
#include <ngx_http.h>
#include <lauxlib.h>
#include "ngx_http_lua_api.h"
#include "ngx_http_lua_dynamic_upstream_module.h"


#define NGX_DELAY_DELETE 100 * 1000

ngx_module_t ngx_http_lua_dynamic_upstream_module;


static ngx_int_t ngx_http_lua_dynamic_upstream_init(ngx_conf_t *cf);
static int ngx_http_lua_dynamic_upstream_create_module(lua_State * L);
static int ngx_http_lua_dynamic_upstream_get_upstreams(lua_State * L);
static int ngx_http_lua_dynamic_upstream_get_servers(lua_State * L);
static int ngx_http_lua_dynamic_upstream_get_primary_peers(lua_State * L);
static int ngx_http_lua_get_peer(lua_State *L, ngx_http_upstream_rr_peer_t *peer, ngx_uint_t id);

static int ngx_http_lua_dynamic_upstream_get_backup_peers(lua_State *L);
static int ngx_http_lua_dynamic_upstream_set_peer_down(lua_State * L);
static int ngx_http_lua_dynamic_upstream_set_peer_weight(lua_State * L);
static int ngx_http_lua_dynamic_upstream_set_peer_max_fails(lua_State * L);
static int ngx_http_lua_dynamic_upstream_set_peer_max_conns(lua_State * L);
static int ngx_http_lua_dynamic_upstream_set_peer_fail_timeout(lua_State * L);

static int ngx_http_lua_dynamic_upstream_add_server(lua_State *L);
static int ngx_http_lua_dynamic_upstream_remove_server(lua_State *L);
static int ngx_http_lua_dynamic_upstream_add_peer(lua_State *L);
static int ngx_http_lua_dynamic_upstream_remove_peer(lua_State *L);

static ngx_http_upstream_main_conf_t * ngx_http_lua_dynamic_upstream_get_upstream_main_conf(lua_State *L);

static ngx_http_upstream_srv_conf_t * ngx_http_lua_dynamic_upstream_find_upstream(lua_State *L, ngx_str_t *host);

static ngx_http_upstream_rr_peers_t *
    ngx_http_lua_dynamic_upstream_get_peers(lua_State *L);
static ngx_http_upstream_rr_peer_t *
    ngx_http_lua_dynamic_upstream_find_peer_by_id(lua_State *L,
    ngx_http_upstream_rr_peers_t *peers, int id);

static int ngx_http_lua_dynamic_upstream_current_upstream_name(lua_State *L);

static ngx_http_upstream_server_t * ngx_http_lua_dynamic_upstream_compare_server(ngx_http_upstream_srv_conf_t * us, ngx_url_t u);

static ngx_http_upstream_srv_conf_t * ngx_http_lua_dynamic_upstream_check_peers(lua_State * L, ngx_url_t u, ngx_http_upstream_server_t ** srv);

static int ngx_http_lua_dynamic_upstream_exist_peer(ngx_http_upstream_rr_peers_t * peers, ngx_url_t u);
static ngx_http_upstream_rr_peer_t *ngx_http_lua_dynamic_upstream_find_peer_by_name(
    ngx_http_upstream_rr_peers_t *peers, ngx_url_t u);
static void ngx_http_lua_dynamic_upstream_init_peer(ngx_http_upstream_rr_peer_t *peer,
    ngx_http_upstream_server_t *us);
static ngx_http_upstream_rr_peers_t *ngx_http_lua_dynamic_upstream_clone_peers(
    ngx_http_upstream_rr_peers_t *src, ngx_http_upstream_rr_peer_t *add,
    ngx_http_upstream_rr_peer_t *remove_target,
    ngx_int_t *removed_weight, ngx_uint_t *removed_down);
static void ngx_http_lua_dynamic_upstream_delay_free_peers(
    ngx_http_upstream_rr_peers_t *peers, ngx_uint_t generation);
static ngx_int_t ngx_http_lua_dynamic_upstream_is_random(
    ngx_http_upstream_srv_conf_t *uscf);
static ngx_int_t ngx_http_lua_dynamic_upstream_reject_zone(lua_State *L,
    ngx_http_upstream_srv_conf_t *uscf);
static ngx_int_t ngx_http_lua_dynamic_upstream_wrap_peer_init(ngx_conf_t *cf);
static ngx_int_t ngx_http_lua_dynamic_upstream_tracked_init_peer(
    ngx_http_request_t *r, ngx_http_upstream_srv_conf_t *us);
static ngx_int_t ngx_http_lua_dynamic_upstream_track_peer_holder(
    ngx_http_request_t *r);
static void ngx_http_lua_dynamic_upstream_peer_holder_cleanup(void *data);
static ngx_uint_t ngx_http_lua_dynamic_upstream_begin_retire_generation(void);
static ngx_flag_t ngx_http_lua_dynamic_upstream_has_active_generation_le(
    ngx_uint_t generation);
static ngx_int_t ngx_http_lua_dynamic_upstream_register_owned_allocation(void *ptr,
    void (*free_handler)(void *data));
static void ngx_http_lua_dynamic_upstream_release_owned_allocation(void *ptr);
static ngx_http_upstream_rr_peers_t *
ngx_http_lua_dynamic_upstream_alloc_dynamic_peers(ngx_uint_t n);
static ngx_http_upstream_rr_peer_t *
ngx_http_lua_dynamic_upstream_dynamic_peers_storage(
    ngx_http_upstream_rr_peers_t *peers);
static void ngx_http_lua_dynamic_upstream_free_dynamic_peers(void *data);
static void ngx_http_lua_dynamic_upstream_free_plain_allocation(void *data);
static ngx_int_t ngx_http_lua_dynamic_upstream_build_random_ranges(lua_State *L,
    ngx_http_upstream_srv_conf_t *uscf, ngx_http_upstream_rr_peers_t *peers,
    ngx_http_upstream_random_range_t **ranges_out);
static void ngx_http_lua_dynamic_upstream_replace_random_ranges(
    ngx_http_upstream_srv_conf_t *uscf,
    ngx_http_upstream_random_range_t *ranges);

#if (NGX_HTTP_LUA_DYNAMIC_UPSTREAM_LEAST_CONN)
static void *ngx_prealloc(ngx_pool_t *pool, void *p, size_t old_size, size_t new_size, ngx_uint_t flag);
#endif

static void ngx_http_lua_dynamic_upstream_event_init(void *peers,
    ngx_uint_t generation);

static void ngx_http_lua_dynamic_upstream_add_delay_delete(ngx_event_t *event);
static void ngx_http_lua_dynamic_upstream_owned_cleanup(ngx_event_t *event);


#if (NGX_HTTP_LUA_DYNAMIC_UPSTREAM_CONSISTENT_HASH)

static int ngx_libc_cdecl
ngx_http_upstream_chash_cmp_points(const void *one,
    const void *two);
static void
ngx_http_upstream_consistent_hash(ngx_http_upstream_rr_peer_t *peer, ngx_http_upstream_chash_points_t *points);
static int
ngx_http_lua_dynamic_upstream_build_consistent_hash_points(lua_State *L,
    ngx_http_upstream_srv_conf_t *uscf, ngx_http_upstream_rr_peers_t *peers,
    ngx_http_upstream_chash_points_t **points_out);
static void
ngx_http_lua_dynamic_upstream_replace_consistent_hash_points(
    ngx_http_upstream_srv_conf_t *uscf,
    ngx_http_upstream_chash_points_t *points);

#endif

#if (NGX_HTTP_LUA_DYNAMIC_UPSTREAM_LEAST_CONN)

static int
ngx_http_lua_dynamic_upstream_least_conn_init(lua_State * L,
    ngx_http_upstream_srv_conf_t *uscf, ngx_uint_t is_backup);
static int
ngx_http_lua_dynamic_upstream_remover_peer_least_conn(lua_State * L,
    ngx_http_upstream_srv_conf_t *us, ngx_uint_t pos, ngx_uint_t is_backup);

#endif

static ngx_http_module_t ngx_http_lua_dynamic_upstream_ctx = {
    NULL,                               /* preconfiguration */
    ngx_http_lua_dynamic_upstream_init, /* postconfiguration */
    NULL,                               /* create main configuration */
    NULL,                               /* init main configuration */
    NULL,                               /* create server configuration */
    NULL,                               /* merge server configuration */
    NULL,                               /* create location configuration */
    NULL,                               /* merge location configuration */
};


ngx_module_t ngx_http_lua_dynamic_upstream_module = {
    NGX_MODULE_V1,
    &ngx_http_lua_dynamic_upstream_ctx,  /* module context */
    NULL,                                /* module directives */
    NGX_HTTP_MODULE,                     /* module type */
    NULL,                                /* init master */
    NULL,                                /* init module */
    NULL,                                /* init process */
    NULL,                                /* init thread */
    NULL,                                /* exit thread */
    NULL,                                /* exit process */
    NULL,                                /* exit master */
    NGX_MODULE_V1_PADDING
};


typedef struct {
    ngx_event_t                              delay_delete_ev;
    ngx_uint_t                               retire_generation;

    void                                    *data;
} ngx_delay_event_t;

typedef struct {
    ngx_queue_t                              queue;
    void                                    *ptr;
    void                                   (*free_handler)(void *data);
    ngx_uint_t                               retire_generation;
    ngx_flag_t                               retire_pending;
} ngx_http_lua_dynamic_upstream_owned_allocation_t;

typedef struct {
    ngx_queue_t                              queue;
    ngx_uint_t                               generation;
    ngx_uint_t                               count;
} ngx_http_lua_dynamic_upstream_generation_t;

typedef struct {
    ngx_queue_t                              queue;
    ngx_http_upstream_srv_conf_t            *uscf;
    ngx_http_upstream_init_peer_pt           init;
} ngx_http_lua_dynamic_upstream_init_peer_wrapper_t;

typedef struct {
    ngx_http_upstream_rr_peers_t             peers;
    ngx_http_upstream_rr_peer_t              peer[1];
} ngx_http_lua_dynamic_upstream_dynamic_peers_t;

static ngx_queue_t                           ngx_http_lua_dynamic_upstream_owned_allocations;
static ngx_queue_t                           ngx_http_lua_dynamic_upstream_active_generations;
static ngx_queue_t                           ngx_http_lua_dynamic_upstream_init_peer_wrappers;
static ngx_flag_t                            ngx_http_lua_dynamic_upstream_owned_allocations_inited;
static ngx_flag_t                            ngx_http_lua_dynamic_upstream_active_generations_inited;
static ngx_flag_t                            ngx_http_lua_dynamic_upstream_init_peer_wrappers_inited;
static ngx_uint_t                            ngx_http_lua_dynamic_upstream_current_generation;
static ngx_event_t                           ngx_http_lua_dynamic_upstream_owned_cleanup_ev;


static ngx_http_lua_dynamic_upstream_owned_allocation_t *
ngx_http_lua_dynamic_upstream_find_owned_allocation(void *ptr)
{
    ngx_queue_t                                *q;
    ngx_http_lua_dynamic_upstream_owned_allocation_t   *alloc;

    if (!ngx_http_lua_dynamic_upstream_owned_allocations_inited) {
        return NULL;
    }

    for (q = ngx_queue_head(&ngx_http_lua_dynamic_upstream_owned_allocations);
         q != ngx_queue_sentinel(&ngx_http_lua_dynamic_upstream_owned_allocations);
         q = ngx_queue_next(q))
    {
        alloc = ngx_queue_data(q, ngx_http_lua_dynamic_upstream_owned_allocation_t,
                               queue);
        if (alloc->ptr == ptr) {
            return alloc;
        }
    }

    return NULL;
}


static ngx_int_t
ngx_http_lua_dynamic_upstream_register_owned_allocation(void *ptr,
    void (*free_handler)(void *data))
{
    ngx_http_lua_dynamic_upstream_owned_allocation_t   *alloc;

    if (!ngx_http_lua_dynamic_upstream_owned_allocations_inited) {
        ngx_queue_init(&ngx_http_lua_dynamic_upstream_owned_allocations);
        ngx_http_lua_dynamic_upstream_owned_allocations_inited = 1;
    }

    alloc = ngx_calloc(sizeof(*alloc), ngx_cycle->log);
    if (alloc == NULL) {
        return NGX_ERROR;
    }

    alloc->ptr = ptr;
    alloc->free_handler = free_handler;
    alloc->retire_generation = 0;
    alloc->retire_pending = 0;
    ngx_queue_insert_tail(&ngx_http_lua_dynamic_upstream_owned_allocations,
                          &alloc->queue);

    return NGX_OK;
}


static void
ngx_http_lua_dynamic_upstream_release_owned_allocation_node(
    ngx_http_lua_dynamic_upstream_owned_allocation_t *alloc)
{
    ngx_queue_remove(&alloc->queue);
    alloc->free_handler(alloc->ptr);
    ngx_free(alloc);
}


static void
ngx_http_lua_dynamic_upstream_release_owned_allocation(void *ptr)
{
    ngx_http_lua_dynamic_upstream_owned_allocation_t   *alloc;

    alloc = ngx_http_lua_dynamic_upstream_find_owned_allocation(ptr);
    if (alloc == NULL) {
        return;
    }

    ngx_http_lua_dynamic_upstream_release_owned_allocation_node(alloc);
}


static ngx_int_t
ngx_http_lua_dynamic_upstream_retain_generation(ngx_uint_t generation)
{
    ngx_queue_t                                   *q;
    ngx_http_lua_dynamic_upstream_generation_t    *holder;

    if (!ngx_http_lua_dynamic_upstream_active_generations_inited) {
        ngx_queue_init(&ngx_http_lua_dynamic_upstream_active_generations);
        ngx_http_lua_dynamic_upstream_active_generations_inited = 1;
    }

    if (!ngx_queue_empty(&ngx_http_lua_dynamic_upstream_active_generations)) {
        q = ngx_queue_last(&ngx_http_lua_dynamic_upstream_active_generations);
        holder = ngx_queue_data(q, ngx_http_lua_dynamic_upstream_generation_t, queue);
        if (holder->generation == generation) {
            holder->count++;
            return NGX_OK;
        }
    }

    holder = ngx_calloc(sizeof(*holder), ngx_cycle->log);
    if (holder == NULL) {
        return NGX_ERROR;
    }

    holder->generation = generation;
    holder->count = 1;
    ngx_queue_insert_tail(&ngx_http_lua_dynamic_upstream_active_generations,
                          &holder->queue);

    return NGX_OK;
}


static void
ngx_http_lua_dynamic_upstream_peer_holder_cleanup(void *data)
{
    ngx_uint_t                             generation;
    ngx_queue_t                           *q;
    ngx_http_lua_dynamic_upstream_generation_t    *holder;

    if (!ngx_http_lua_dynamic_upstream_active_generations_inited) {
        return;
    }

    generation = *(ngx_uint_t *) data;

    for (q = ngx_queue_head(&ngx_http_lua_dynamic_upstream_active_generations);
         q != ngx_queue_sentinel(&ngx_http_lua_dynamic_upstream_active_generations);
         q = ngx_queue_next(q))
    {
        holder = ngx_queue_data(q, ngx_http_lua_dynamic_upstream_generation_t, queue);
        if (holder->generation != generation) {
            continue;
        }

        if (holder->count) {
            holder->count--;
        }

        if (holder->count == 0) {
            ngx_queue_remove(q);
            ngx_free(holder);
        }

        return;
    }
}


static ngx_int_t
ngx_http_lua_dynamic_upstream_track_peer_holder(ngx_http_request_t *r)
{
    ngx_pool_cleanup_t                    *cln;
    ngx_uint_t                            *generation;

    cln = ngx_pool_cleanup_add(r->pool, sizeof(ngx_uint_t));
    if (cln == NULL) {
        return NGX_ERROR;
    }

    generation = cln->data;
    *generation = ngx_http_lua_dynamic_upstream_current_generation;

    if (ngx_http_lua_dynamic_upstream_retain_generation(*generation) != NGX_OK) {
        return NGX_ERROR;
    }

    cln->handler = ngx_http_lua_dynamic_upstream_peer_holder_cleanup;

    return NGX_OK;
}


static ngx_uint_t
ngx_http_lua_dynamic_upstream_begin_retire_generation(void)
{
    ngx_uint_t  generation;

    generation = ngx_http_lua_dynamic_upstream_current_generation;
    ngx_http_lua_dynamic_upstream_current_generation++;

    return generation;
}


static ngx_flag_t
ngx_http_lua_dynamic_upstream_has_active_generation_le(ngx_uint_t generation)
{
    ngx_queue_t                                   *q;
    ngx_http_lua_dynamic_upstream_generation_t    *holder;

    if (!ngx_http_lua_dynamic_upstream_active_generations_inited
        || ngx_queue_empty(&ngx_http_lua_dynamic_upstream_active_generations))
    {
        return 0;
    }

    q = ngx_queue_head(&ngx_http_lua_dynamic_upstream_active_generations);
    holder = ngx_queue_data(q, ngx_http_lua_dynamic_upstream_generation_t, queue);

    return holder->generation <= generation;
}


static void
ngx_http_lua_dynamic_upstream_schedule_owned_cleanup(void)
{
    ngx_event_t                         *ev;

    ev = &ngx_http_lua_dynamic_upstream_owned_cleanup_ev;

    if (ev->timer_set) {
        return;
    }

    ev->handler = ngx_http_lua_dynamic_upstream_owned_cleanup;
    ev->log = ngx_cycle->log;
    ev->data = NULL;
    ev->cancelable = 1;

    ngx_add_timer(ev, NGX_DELAY_DELETE);
}


static void
ngx_http_lua_dynamic_upstream_owned_cleanup(ngx_event_t *event)
{
    ngx_queue_t                                      *q, *next;
    ngx_flag_t                                        pending;
    ngx_http_lua_dynamic_upstream_owned_allocation_t *alloc;

    (void) event;

    if (!ngx_http_lua_dynamic_upstream_owned_allocations_inited
        || ngx_queue_empty(&ngx_http_lua_dynamic_upstream_owned_allocations))
    {
        return;
    }

    pending = 0;

    for (q = ngx_queue_head(&ngx_http_lua_dynamic_upstream_owned_allocations);
         q != ngx_queue_sentinel(&ngx_http_lua_dynamic_upstream_owned_allocations);
         q = next)
    {
        next = ngx_queue_next(q);
        alloc = ngx_queue_data(q,
                               ngx_http_lua_dynamic_upstream_owned_allocation_t,
                               queue);

        if (!alloc->retire_pending) {
            continue;
        }

        if (ngx_http_lua_dynamic_upstream_has_active_generation_le(
                alloc->retire_generation))
        {
            pending = 1;
            continue;
        }

        ngx_http_lua_dynamic_upstream_release_owned_allocation_node(alloc);
    }

    if (pending) {
        ngx_http_lua_dynamic_upstream_schedule_owned_cleanup();
    }
}


static void
ngx_http_lua_dynamic_upstream_event_init(void *peers, ngx_uint_t generation)
{
    ngx_delay_event_t                                 *delay_event;
    ngx_http_lua_dynamic_upstream_owned_allocation_t  *alloc;

    alloc = ngx_http_lua_dynamic_upstream_find_owned_allocation(peers);
    if (alloc == NULL) {
        return;
    }

    if (!ngx_http_lua_dynamic_upstream_has_active_generation_le(generation)) {
        ngx_http_lua_dynamic_upstream_release_owned_allocation_node(alloc);
        return;
    }

    delay_event = ngx_calloc(sizeof(*delay_event), ngx_cycle->log);
    if (delay_event == NULL) {
        ngx_log_error(NGX_LOG_ERR, ngx_cycle->log, 0,
                      "http_lua_upstream_event_init: calloc failed, "
                      "fallback to shared cleanup timer");
        alloc->retire_generation = generation;
        alloc->retire_pending = 1;
        ngx_http_lua_dynamic_upstream_schedule_owned_cleanup();
        return;
    }

    delay_event->delay_delete_ev.handler = ngx_http_lua_dynamic_upstream_add_delay_delete;
    delay_event->delay_delete_ev.log = ngx_cycle->log;
    delay_event->delay_delete_ev.data = delay_event;
    delay_event->delay_delete_ev.cancelable = 1;
    delay_event->delay_delete_ev.timer_set = 0;
    delay_event->retire_generation = generation;

    delay_event->data = peers;
    ngx_add_timer(&delay_event->delay_delete_ev, NGX_DELAY_DELETE);
}


static void
ngx_http_lua_dynamic_upstream_add_delay_delete(ngx_event_t *event)
{
    ngx_delay_event_t   *delay_event;

    delay_event = event->data;

    if (ngx_http_lua_dynamic_upstream_has_active_generation_le(
            delay_event->retire_generation))
    {
        ngx_add_timer(&delay_event->delay_delete_ev, NGX_DELAY_DELETE);
        return;
    }

    ngx_http_lua_dynamic_upstream_release_owned_allocation(delay_event->data);
    ngx_free(delay_event);
}


static ngx_int_t
ngx_http_lua_dynamic_upstream_init(ngx_conf_t *cf)
{
    if (ngx_http_lua_add_package_preload(cf, "ngx.dynamic_upstream",
                                         ngx_http_lua_dynamic_upstream_create_module)
        != NGX_OK)
    {
        return NGX_ERROR;
    }

    if (ngx_http_lua_dynamic_upstream_wrap_peer_init(cf) != NGX_OK) {
        return NGX_ERROR;
    }

    return NGX_OK;
}


static ngx_http_upstream_init_peer_pt
ngx_http_lua_dynamic_upstream_find_original_init_peer(
    ngx_http_upstream_srv_conf_t *uscf)
{
    ngx_queue_t                                       *q;
    ngx_http_lua_dynamic_upstream_init_peer_wrapper_t *wrapper;

    if (!ngx_http_lua_dynamic_upstream_init_peer_wrappers_inited) {
        return NULL;
    }

    for (q = ngx_queue_head(&ngx_http_lua_dynamic_upstream_init_peer_wrappers);
         q != ngx_queue_sentinel(&ngx_http_lua_dynamic_upstream_init_peer_wrappers);
         q = ngx_queue_next(q))
    {
        wrapper = ngx_queue_data(q,
                                 ngx_http_lua_dynamic_upstream_init_peer_wrapper_t,
                                 queue);
        if (wrapper->uscf == uscf) {
            return wrapper->init;
        }
    }

    return NULL;
}


static ngx_int_t
ngx_http_lua_dynamic_upstream_tracked_init_peer(ngx_http_request_t *r,
    ngx_http_upstream_srv_conf_t *us)
{
    ngx_int_t                      rc;
    ngx_http_upstream_init_peer_pt init;

    init = ngx_http_lua_dynamic_upstream_find_original_init_peer(us);
    if (init == NULL) {
        return NGX_ERROR;
    }

    rc = init(r, us);
    if (rc != NGX_OK) {
        return rc;
    }

    if (ngx_http_lua_dynamic_upstream_track_peer_holder(r) != NGX_OK) {
        return NGX_ERROR;
    }

    return NGX_OK;
}


static ngx_int_t
ngx_http_lua_dynamic_upstream_wrap_peer_init(ngx_conf_t *cf)
{
    ngx_uint_t                               i;
    ngx_http_upstream_main_conf_t           *umcf;
    ngx_http_upstream_srv_conf_t           **uscfp;
    ngx_http_upstream_srv_conf_t            *uscf;
    ngx_http_lua_dynamic_upstream_init_peer_wrapper_t *wrapper;

    if (!ngx_http_lua_dynamic_upstream_init_peer_wrappers_inited) {
        ngx_queue_init(&ngx_http_lua_dynamic_upstream_init_peer_wrappers);
        ngx_http_lua_dynamic_upstream_init_peer_wrappers_inited = 1;
    }

    umcf = ngx_http_conf_get_module_main_conf(cf, ngx_http_upstream_module);
    uscfp = umcf->upstreams.elts;

    for (i = 0; i < umcf->upstreams.nelts; i++) {
        uscf = uscfp[i];

        if (uscf->peer.init == NULL
            || uscf->peer.init == ngx_http_lua_dynamic_upstream_tracked_init_peer)
        {
            continue;
        }

        wrapper = ngx_pcalloc(cf->pool, sizeof(*wrapper));
        if (wrapper == NULL) {
            return NGX_ERROR;
        }

        wrapper->uscf = uscf;
        wrapper->init = uscf->peer.init;
        ngx_queue_insert_tail(&ngx_http_lua_dynamic_upstream_init_peer_wrappers,
                              &wrapper->queue);

        uscf->peer.init = ngx_http_lua_dynamic_upstream_tracked_init_peer;
    }

    return NGX_OK;
}


static int
ngx_http_lua_dynamic_upstream_create_module(lua_State * L)
{
    lua_createtable(L, 0, 14);

    lua_pushcfunction(L, ngx_http_lua_dynamic_upstream_get_upstreams);
    lua_setfield(L, -2, "get_upstreams");

    lua_pushcfunction(L, ngx_http_lua_dynamic_upstream_get_servers);
    lua_setfield(L, -2, "get_servers");

    lua_pushcfunction(L, ngx_http_lua_dynamic_upstream_get_primary_peers);
    lua_setfield(L, -2, "get_primary_peers");

    lua_pushcfunction(L, ngx_http_lua_dynamic_upstream_get_backup_peers);
    lua_setfield(L, -2, "get_backup_peers");

    lua_pushcfunction(L, ngx_http_lua_dynamic_upstream_set_peer_down);
    lua_setfield(L, -2, "set_peer_down");

    lua_pushcfunction(L, ngx_http_lua_dynamic_upstream_set_peer_weight);
    lua_setfield(L, -2, "set_peer_weight");

    lua_pushcfunction(L, ngx_http_lua_dynamic_upstream_set_peer_max_fails);
    lua_setfield(L, -2, "set_peer_max_fails");

    lua_pushcfunction(L, ngx_http_lua_dynamic_upstream_set_peer_max_conns);
    lua_setfield(L, -2, "set_peer_max_conns");

    lua_pushcfunction(L, ngx_http_lua_dynamic_upstream_set_peer_fail_timeout);
    lua_setfield(L, -2, "set_peer_fail_timeout");

    lua_pushcfunction(L, ngx_http_lua_dynamic_upstream_add_server);
    lua_setfield(L, -2, "add_server");

    lua_pushcfunction(L, ngx_http_lua_dynamic_upstream_add_peer);
    lua_setfield(L, -2, "add_peer");

    lua_pushcfunction(L, ngx_http_lua_dynamic_upstream_remove_server);
    lua_setfield(L, -2, "remove_server");

    lua_pushcfunction(L, ngx_http_lua_dynamic_upstream_remove_peer);
    lua_setfield(L, -2, "remove_peer");

    lua_pushcfunction(L, ngx_http_lua_dynamic_upstream_current_upstream_name);
    lua_setfield(L, -2, "current_upstream_name");

    return 1;
}


static ngx_http_upstream_server_t*
ngx_http_lua_dynamic_upstream_compare_server(ngx_http_upstream_srv_conf_t * us, ngx_url_t u )
{
    ngx_uint_t                       i, j;
    size_t                           len;
    ngx_http_upstream_server_t      *server = NULL;

    if (us->servers == NULL || us->servers->nelts == 0) {
        return NULL;
    }

    server = us->servers->elts;

    for (i = 0; i < us->servers->nelts; ++i) {
        for(j = 0; j < server[i].naddrs; ++j) {

            len = server[i].addrs[j].name.len;
            if (len == u.url.len && ngx_memcmp(u.url.data, server[i].addrs[j].name.data, u.url.len) == 0) {

                return  &server[i];
            } 
        }
    }

    return NULL;
}


static ngx_int_t
ngx_http_lua_dynamic_upstream_is_random(ngx_http_upstream_srv_conf_t *uscf)
{
    ngx_http_upstream_random_srv_conf_t     *rcf;

    rcf = ngx_http_conf_upstream_srv_conf(uscf,
                                          ngx_http_upstream_random_module);

    return (rcf != NULL && rcf->ranges != NULL);
}


static ngx_int_t
ngx_http_lua_dynamic_upstream_reject_zone(lua_State *L,
    ngx_http_upstream_srv_conf_t *uscf)
{
#if (NGX_HTTP_UPSTREAM_ZONE)
    ngx_http_upstream_rr_peers_t          *peers;

    peers = uscf->peer.data;
    if (peers != NULL && peers->shpool) {
        lua_pushnil(L);
        lua_pushliteral(L, "upstream zone is not supported");
        return NGX_DECLINED;
    }
#else
    (void) L;
    (void) uscf;
#endif

    return NGX_OK;
}


static ngx_http_upstream_rr_peers_t *
ngx_http_lua_dynamic_upstream_alloc_dynamic_peers(ngx_uint_t n)
{
    size_t                                           size;
    ngx_http_lua_dynamic_upstream_dynamic_peers_t   *block;

    size = offsetof(ngx_http_lua_dynamic_upstream_dynamic_peers_t, peer)
           + sizeof(ngx_http_upstream_rr_peer_t) * n;

    block = ngx_calloc(size, ngx_cycle->log);
    if (block == NULL) {
        return NULL;
    }

    if (ngx_http_lua_dynamic_upstream_register_owned_allocation(&block->peers,
            ngx_http_lua_dynamic_upstream_free_dynamic_peers)
        != NGX_OK)
    {
        ngx_free(block);
        return NULL;
    }

    return &block->peers;
}


static ngx_http_upstream_rr_peer_t *
ngx_http_lua_dynamic_upstream_dynamic_peers_storage(
    ngx_http_upstream_rr_peers_t *peers)
{
    ngx_http_lua_dynamic_upstream_dynamic_peers_t   *block;

    block = (ngx_http_lua_dynamic_upstream_dynamic_peers_t *)
            ((u_char *) peers
             - offsetof(ngx_http_lua_dynamic_upstream_dynamic_peers_t, peers));

    return block->peer;
}


static void
ngx_http_lua_dynamic_upstream_free_dynamic_peers(void *data)
{
    ngx_http_lua_dynamic_upstream_dynamic_peers_t   *block;

    block = (ngx_http_lua_dynamic_upstream_dynamic_peers_t *)
            ((u_char *) data
             - offsetof(ngx_http_lua_dynamic_upstream_dynamic_peers_t, peers));

    ngx_free(block);
}


static void
ngx_http_lua_dynamic_upstream_free_plain_allocation(void *data)
{
    ngx_free(data);
}


static ngx_int_t
ngx_http_lua_dynamic_upstream_build_random_ranges(lua_State *L,
    ngx_http_upstream_srv_conf_t *uscf, ngx_http_upstream_rr_peers_t *peers,
    ngx_http_upstream_random_range_t **ranges_out)
{
    size_t                                size;
    ngx_uint_t                            i, total_weight;
    ngx_http_upstream_rr_peer_t          *peer;
    ngx_http_upstream_random_range_t     *ranges;
    ngx_http_upstream_random_srv_conf_t  *rcf;

    *ranges_out = NULL;

    rcf = ngx_http_conf_upstream_srv_conf(uscf, ngx_http_upstream_random_module);
    if (rcf == NULL || rcf->ranges == NULL) {
        return 0;
    }

    size = peers->number * sizeof(ngx_http_upstream_random_range_t);
    ranges = ngx_alloc(size, ngx_cycle->log);
    if (ranges == NULL) {
        lua_pushnil(L);
        lua_pushliteral(L, "ranges alloc fail");
        return 2;
    }

    if (ngx_http_lua_dynamic_upstream_register_owned_allocation(ranges,
            ngx_http_lua_dynamic_upstream_free_plain_allocation)
        != NGX_OK)
    {
        ngx_free(ranges);
        lua_pushnil(L);
        lua_pushliteral(L, "ranges alloc fail");
        return 2;
    }

    total_weight = 0;
    for (peer = peers->peer, i = 0; peer; peer = peer->next, i++) {
        ranges[i].peer = peer;
        ranges[i].range = total_weight;
        total_weight += peer->weight;
    }

    *ranges_out = ranges;
    return 0;
}


static void
ngx_http_lua_dynamic_upstream_replace_random_ranges(
    ngx_http_upstream_srv_conf_t *uscf,
    ngx_http_upstream_random_range_t *ranges)
{
    ngx_http_upstream_random_srv_conf_t  *rcf;
    ngx_http_upstream_random_range_t     *old_ranges;

    rcf = ngx_http_conf_upstream_srv_conf(uscf, ngx_http_upstream_random_module);
    if (rcf == NULL || rcf->ranges == NULL || ranges == NULL) {
        return;
    }

    old_ranges = rcf->ranges;
    rcf->ranges = ranges;
    ngx_http_lua_dynamic_upstream_release_owned_allocation(old_ranges);
}


/*
 * the function is set the specified server weight
 *
*/
static int
ngx_http_lua_dynamic_upstream_set_peer_weight(lua_State * L)
{
    int                                   id;
    ngx_http_upstream_rr_peer_t          *peer;
    ngx_http_upstream_rr_peers_t         *peers;
    ngx_http_upstream_rr_peers_t         *primary_peers;
    ngx_http_upstream_srv_conf_t         *uscf;
    ngx_http_upstream_random_range_t     *ranges;
    ngx_str_t                             host;
    ngx_int_t                             diff_weight;
    ngx_int_t                             new_weight;
    ngx_int_t                             old_weight;
    ngx_int_t                             old_effective_weight;
    ngx_int_t                             old_current_weight;
    ngx_uint_t                            old_total_weight;

#if (NGX_HTTP_LUA_DYNAMIC_UPSTREAM_CONSISTENT_HASH)
    ngx_http_upstream_chash_points_t     *points;
#endif

    if (lua_gettop(L) != 4) {
        return luaL_error(L, "exactly 4 arguments expected");
    }

    host.data = (u_char *) luaL_checklstring(L, 1, &host.len);
    uscf = ngx_http_lua_dynamic_upstream_find_upstream(L, &host);
    if (uscf == NULL) {
        lua_pushnil(L);
        lua_pushliteral(L, "upstream not found");
        return 2;
    }

    peers = ngx_http_lua_dynamic_upstream_get_peers(L);
    if (peers == NULL) {
        return 2;
    }

    ranges = NULL;
#if (NGX_HTTP_LUA_DYNAMIC_UPSTREAM_CONSISTENT_HASH)
    points = NULL;
#endif

    id = luaL_checkint(L, 3);

    ngx_http_upstream_rr_peers_wlock(peers);

    peer = ngx_http_lua_dynamic_upstream_find_peer_by_id(L, peers, id);
    if (peer == NULL) {
        ngx_http_upstream_rr_peers_unlock(peers);
        return 2;
    }

    new_weight = (ngx_int_t) luaL_checkint(L, 4);
    if (new_weight < 1) {
        ngx_http_upstream_rr_peers_unlock(peers);
        lua_pushnil(L);
        lua_pushliteral(L, "must be greater than 0");
        return 2;
    }

    diff_weight = new_weight - peer->weight;
    old_weight = peer->weight;
    old_effective_weight = peer->effective_weight;
    old_current_weight = peer->current_weight;
    old_total_weight = peers->total_weight;

    peer->weight = new_weight;
    peer->effective_weight = new_weight;
    peer->current_weight += diff_weight;
    peers->total_weight += diff_weight;
    peers->weighted = (peers->total_weight != peers->number);

    primary_peers = uscf->peer.data;
    if (ngx_http_lua_dynamic_upstream_build_random_ranges(L, uscf, primary_peers,
                                                  &ranges))
    {
        goto rollback;
    }

#if (NGX_HTTP_LUA_DYNAMIC_UPSTREAM_CONSISTENT_HASH)
    if (ngx_http_lua_dynamic_upstream_build_consistent_hash_points(L, uscf,
            primary_peers, &points))
    {
        goto rollback;
    }
#endif

    ngx_http_upstream_rr_peers_unlock(peers);

    ngx_http_lua_dynamic_upstream_replace_random_ranges(uscf, ranges);

#if (NGX_HTTP_LUA_DYNAMIC_UPSTREAM_CONSISTENT_HASH)
    ngx_http_lua_dynamic_upstream_replace_consistent_hash_points(uscf, points);
#endif

    lua_pushinteger(L, (lua_Integer) new_weight);
    return 1;

rollback:
    peer->weight = old_weight;
    peer->effective_weight = old_effective_weight;
    peer->current_weight = old_current_weight;
    peers->total_weight = old_total_weight;
    peers->weighted = (peers->total_weight != peers->number);

    ngx_http_upstream_rr_peers_unlock(peers);

    if (ranges != NULL) {
        ngx_http_lua_dynamic_upstream_release_owned_allocation(ranges);
    }

#if (NGX_HTTP_LUA_DYNAMIC_UPSTREAM_CONSISTENT_HASH)
    if (points != NULL) {
        ngx_http_lua_dynamic_upstream_release_owned_allocation(points);
    }
#endif

    return 2;
}


/*
 * the function is set the specified server max_fails
 *
*/
static int
ngx_http_lua_dynamic_upstream_set_peer_max_fails(lua_State * L)
{
    int                                   id;
    ngx_http_upstream_rr_peer_t          *peer;
    ngx_http_upstream_rr_peers_t         *peers;
    ngx_int_t                             max_fails;
    ngx_uint_t                            new_max_fails;

    if (lua_gettop(L) != 4) {
        return luaL_error(L, "exactly 4 arguments expected");
    }

    peers = ngx_http_lua_dynamic_upstream_get_peers(L);
    if (peers == NULL) {
        return 2;
    }

    id = luaL_checkint(L, 3);

    ngx_http_upstream_rr_peers_wlock(peers);

    peer = ngx_http_lua_dynamic_upstream_find_peer_by_id(L, peers, id);
    if (peer == NULL) {
        ngx_http_upstream_rr_peers_unlock(peers);
        return 2;
    }

    max_fails = (ngx_int_t) luaL_checkint(L, 4);
    if (max_fails < 0) {
        ngx_http_upstream_rr_peers_unlock(peers);
        lua_pushnil(L);
        lua_pushliteral(L, "must be greater than or equal to 0");
        return 2;
    }

    new_max_fails = (ngx_uint_t) max_fails;
    peer->max_fails = new_max_fails;

    ngx_http_upstream_rr_peers_unlock(peers);

    lua_pushinteger(L, (lua_Integer) new_max_fails);
    return 1;
}


/*
 * the function is set the specified server max_conns
 *
*/
static int
ngx_http_lua_dynamic_upstream_set_peer_max_conns(lua_State * L)
{
    int                                   id;
    ngx_http_upstream_rr_peer_t          *peer;
    ngx_http_upstream_rr_peers_t         *peers;
    ngx_int_t                             max_conns;
    ngx_uint_t                            new_max_conns;

    if (lua_gettop(L) != 4) {
        return luaL_error(L, "exactly 4 arguments expected");
    }

    peers = ngx_http_lua_dynamic_upstream_get_peers(L);
    if (peers == NULL) {
        return 2;
    }

    id = luaL_checkint(L, 3);

    ngx_http_upstream_rr_peers_wlock(peers);

    peer = ngx_http_lua_dynamic_upstream_find_peer_by_id(L, peers, id);
    if (peer == NULL) {
        ngx_http_upstream_rr_peers_unlock(peers);
        return 2;
    }

    max_conns = (ngx_int_t) luaL_checkint(L, 4);
    if (max_conns < 0) {
        ngx_http_upstream_rr_peers_unlock(peers);
        lua_pushnil(L);
        lua_pushliteral(L, "must be greater than or equal to 0");
        return 2;
    }

    new_max_conns = (ngx_uint_t) max_conns;
    peer->max_conns = new_max_conns;

    ngx_http_upstream_rr_peers_unlock(peers);

    lua_pushinteger(L, (lua_Integer) new_max_conns);
    return 1;
}


/*
 * the function is set the specified server fail_timeout
 *
*/
static int
ngx_http_lua_dynamic_upstream_set_peer_fail_timeout(lua_State * L)
{
    int                                   id;
    ngx_http_upstream_rr_peer_t          *peer;
    ngx_http_upstream_rr_peers_t         *peers;
    time_t                                new_fail_timeout;

    if (lua_gettop(L) != 4) {
        return luaL_error(L, "exactly 4 arguments expected");
    }

    peers = ngx_http_lua_dynamic_upstream_get_peers(L);
    if (peers == NULL) {
        return 2;
    }

    id = luaL_checkint(L, 3);

    ngx_http_upstream_rr_peers_wlock(peers);

    peer = ngx_http_lua_dynamic_upstream_find_peer_by_id(L, peers, id);
    if (peer == NULL) {
        ngx_http_upstream_rr_peers_unlock(peers);
        return 2;
    }

    new_fail_timeout = (time_t) luaL_checkint(L, 4);
    if (new_fail_timeout < 1) {
        ngx_http_upstream_rr_peers_unlock(peers);
        lua_pushnil(L);
        lua_pushliteral(L, "must be greater than 0");
        return 2;
    }

    peer->fail_timeout = new_fail_timeout;

    ngx_http_upstream_rr_peers_unlock(peers);

    lua_pushinteger(L, (lua_Integer) new_fail_timeout);
    return 1;
}


/*
 * The function is dynamically add a server to upstream 
 * server ,but not added it to the back-end peer.
 * 
*/
static int
ngx_http_lua_dynamic_upstream_add_server(lua_State * L)
{
    ngx_str_t                         host, server_str;
    ngx_http_upstream_server_t       *us;
    ngx_http_upstream_srv_conf_t     *uscf;
    ngx_url_t                         u;
    ngx_http_request_t               *r;
    ngx_int_t                         weight, max_fails, max_conns;
    ngx_uint_t                        backup;
    time_t                            fail_timeout;
    int                               nargs;

    nargs = lua_gettop(L);
    if (nargs != 6 && nargs != 7) {
        return luaL_error(L, "6 or 7 arguments expected: upstream, ip:port, weight, max_fails, fail_timeout, backup[, max_conns]");
    }

    r = ngx_http_lua_get_request(L);
    if (r == NULL) {
        lua_pushnil(L);
        lua_pushliteral(L, "no request object found");
        return 2;
    }

    host.data = (u_char *) luaL_checklstring(L, 1, &host.len);
    server_str.data = (u_char *) luaL_checklstring(L, 2, &server_str.len);

    weight = (ngx_int_t) luaL_checkinteger(L, 3);
    max_fails = (ngx_int_t) luaL_checkinteger(L, 4);
    fail_timeout = (time_t) luaL_checkinteger(L, 5);
    backup = lua_toboolean(L, 6);
    max_conns = (nargs == 7) ? (ngx_int_t) luaL_checkinteger(L, 7) : 0;

    if (weight < 1) {
        lua_pushnil(L);
        lua_pushliteral(L, "weight must be greater than 0");
        return 2;
    }

    if (max_fails < 0) {
        lua_pushnil(L);
        lua_pushliteral(L, "max_fails must be greater than or equal to 0");
        return 2;
    }

    if (fail_timeout < 1) {
        lua_pushnil(L);
        lua_pushliteral(L, "fail_timeout must be greater than 0");
        return 2;
    }

    if (max_conns < 0) {
        lua_pushnil(L);
        lua_pushliteral(L, "max_conns must be greater than or equal to 0");
        return 2;
    }

    // 3. 查找 Upstream
    uscf = ngx_http_lua_dynamic_upstream_find_upstream(L, &host);
    if (uscf == NULL) {
        lua_pushnil(L);
        lua_pushliteral(L, "upstream \"");
        lua_pushlstring(L, (char *) host.data, host.len);
        lua_pushliteral(L, "\" not found");
        lua_concat(L, 3);
        return 2;
    }

    if (ngx_http_lua_dynamic_upstream_reject_zone(L, uscf) != NGX_OK) {
        return 2;
    }

    if (uscf->servers == NULL) {
        lua_pushnil(L);
        lua_pushliteral(L, "upstream servers array is not initialized");
        return 2;
    }

    if (ngx_http_lua_dynamic_upstream_is_random(uscf)) {
        lua_pushnil(L);
        lua_pushliteral(L, "upstream random is not supported");
        return 2;
    }

    ngx_memzero(&u, sizeof(ngx_url_t));
    u.url = server_str;
    u.default_port = 80;

    if (ngx_http_lua_dynamic_upstream_compare_server(uscf, u) != NULL) {
        lua_pushnil(L);
        lua_pushliteral(L, "server already exists");
        return 2;
    }

    if (ngx_parse_url(uscf->servers->pool, &u) != NGX_OK) {
        if (u.err) {
            lua_pushnil(L);
            lua_pushfstring(L, "URL parse error: %s", u.err);
        } else {
            lua_pushnil(L);
            lua_pushliteral(L, "URL parse error");
        }
        return 2;
    }

    if (u.naddrs != 1) {
        lua_pushnil(L);
        lua_pushliteral(L, "server must resolve to exactly one address");
        return 2;
    }

    u.url.data = ngx_pcalloc(uscf->servers->pool, server_str.len + 1);
    if (u.url.data == NULL) {
        lua_pushnil(L);
        lua_pushliteral(L, "memory allocation failed");
        return 2;
    }
    ngx_memcpy(u.url.data, server_str.data, server_str.len);
    u.url.len = server_str.len;

    us = ngx_array_push(uscf->servers);
    if (us == NULL) {
        lua_pushnil(L);
        lua_pushliteral(L, "failed to expand servers array");
        return 2;
    }

    ngx_memzero(us, sizeof(ngx_http_upstream_server_t));
    us->name = u.url;
    us->addrs = u.addrs;
    us->naddrs = u.naddrs;
    us->weight = weight;
    us->max_fails = max_fails;
    us->fail_timeout = fail_timeout;
    us->backup = backup;
    us->down = 0; // 显式初始化
    us->max_conns = (ngx_uint_t) max_conns;

    lua_pushboolean(L, 1);
    return 1;
}

/*
 * The function is remove a server from ngx_http_upstream_srv_conf_t servers.  
 * 
*/
static int
ngx_http_lua_dynamic_upstream_remove_server(lua_State * L)
{
    ngx_uint_t                           i, j;
    ngx_str_t                            host;
    ngx_http_upstream_server_t          *servers; // 指向数组首地址
    ngx_http_upstream_srv_conf_t        *uscf;
    ngx_http_request_t                  *r;
    ngx_url_t                            u;
    ngx_uint_t                           found;

    if (lua_gettop(L) != 2) {
        lua_pushnil(L);
        lua_pushliteral(L, "exactly two arguments expected");
        return 2;
    }

    r = ngx_http_lua_get_request(L);
    if (r == NULL) {
        lua_pushnil(L);
        lua_pushliteral(L, "no request object found");
        return 2;
    }

    host.data = (u_char *) luaL_checklstring(L, 1, &host.len);

    ngx_memzero(&u, sizeof (ngx_url_t));
    u.url.data = (u_char *) luaL_checklstring(L, 2, &u.url.len);
    u.default_port = 80;

    uscf = ngx_http_lua_dynamic_upstream_find_upstream(L, &host);
    if (uscf == NULL) {
        lua_pushnil(L);
        lua_pushliteral(L, "upstream not found");
        return 2;
    }

    if (ngx_http_lua_dynamic_upstream_reject_zone(L, uscf) != NGX_OK) {
        return 2;
    }

    if (uscf->servers == NULL || uscf->servers->nelts == 0) {
        lua_pushnil(L);
        lua_pushliteral(L, "upstream servers is empty");
        return 2;
    }

    if (ngx_http_lua_dynamic_upstream_is_random(uscf)) {
        lua_pushnil(L);
        lua_pushliteral(L, "upstream random is not supported");
        return 2;
    }

    if (uscf->servers->nelts == 1) { 
        lua_pushnil(L);
        lua_pushliteral(L, "last server cannot be removed");
        return 2;
    }

    servers = uscf->servers->elts;
    found = 0;

    for (i = 0; i < uscf->servers->nelts; i++) {
        if (servers[i].name.len == u.url.len &&
            ngx_memcmp(servers[i].name.data, u.url.data, u.url.len) == 0)
        {
            found = 1;
        }
        else if (servers[i].naddrs > 0 &&
                 servers[i].addrs[0].name.len == u.url.len &&
                 ngx_memcmp(servers[i].addrs[0].name.data, u.url.data, u.url.len) == 0)
        {
            found = 1;
        }

        if (found) {
            for (j = i; j < uscf->servers->nelts - 1; j++) {
                servers[j] = servers[j + 1];
            }

            uscf->servers->nelts--;

            lua_pushboolean(L, 1);
            return 1;
        }
    }

    lua_pushnil(L);
    lua_pushliteral(L, "server not found");
    return 2;
}


#if (NGX_HTTP_LUA_DYNAMIC_UPSTREAM_CONSISTENT_HASH)

static int ngx_libc_cdecl
ngx_http_upstream_chash_cmp_points(const void *one, const void *two)
{
    ngx_http_upstream_chash_point_t *first =
                                       (ngx_http_upstream_chash_point_t *) one;
    ngx_http_upstream_chash_point_t *second =
                                       (ngx_http_upstream_chash_point_t *) two;

    if (first->hash < second->hash) {
        return -1;

    } else if (first->hash > second->hash) {
        return 1;

    } else {
        return 0;
    }
}

static void
ngx_http_upstream_consistent_hash(ngx_http_upstream_rr_peer_t *peer, 
                                          ngx_http_upstream_chash_points_t *points)
{
    ngx_str_t                             *server;
    u_char                                *host, *port, c;
    ngx_uint_t                             npoints, j;
    uint32_t                               hash, base_hash;
    size_t                                 host_len, port_len;
    union {
        uint32_t                            value;
        u_char                              byte[4];
    } prev_hash;


    server = &peer->server;
    if (server->len >= 5
        && ngx_strncasecmp(server->data, (u_char *) "unix:", 5) == 0)
    {
        host = server->data + 5;
        host_len = server->len - 5;
        port = NULL;
        port_len = 0;
        goto done;
    }

    for (j = 0; j < server->len; j++) {
        c = server->data[server->len - j - 1];

        if (c == ':') {
            host = server->data;
            host_len = server->len - j - 1;
            port = server->data + server->len - j;
            port_len = j;
            goto done;
        }

        if (c < '0' || c > '9') {
            break;
        }
    }

    host = server->data;
    host_len = server->len;
    port = NULL;
    port_len = 0;

    done:

        ngx_crc32_init(base_hash);
        ngx_crc32_update(&base_hash, host, host_len);
        ngx_crc32_update(&base_hash, (u_char *) "", 1);
        ngx_crc32_update(&base_hash, port, port_len);

        prev_hash.value = 0;
        npoints = peer->weight * 160;

        for(j = 0; j < npoints; j++) {
            hash = base_hash;

            ngx_crc32_update(&hash, prev_hash.byte, 4);
            ngx_crc32_final(hash);

            points->point[points->number].hash = hash;
            points->point[points->number].server = server;
            points->number++;
#if (NGX_HAVE_LITTLE_ENDIAN)
            prev_hash.value = hash;
#else
            prev_hash.byte[0] = (u_char) (hash & 0xff);
            prev_hash.byte[1] = (u_char) ((hash >> 8) & 0xff);
            prev_hash.byte[2] = (u_char) ((hash >> 16) & 0xff);
            prev_hash.byte[3] = (u_char) ((hash >> 24) & 0xff);
#endif
        }
}


static int
ngx_http_lua_dynamic_upstream_build_consistent_hash_points(lua_State *L,
    ngx_http_upstream_srv_conf_t *uscf, ngx_http_upstream_rr_peers_t *peers,
    ngx_http_upstream_chash_points_t **points_out)
{
    ngx_uint_t                           npoints, i, j;
    ngx_http_upstream_chash_points_t    *points;
    ngx_http_upstream_hash_srv_conf_t   *hcf;
    size_t                               size;
    ngx_http_upstream_rr_peer_t         *peer;

    *points_out = NULL;

    hcf = ngx_http_conf_upstream_srv_conf(uscf, ngx_http_upstream_hash_module);
    if (hcf->points == NULL) {
        return 0;
    }

    npoints = peers->total_weight * 160;
    size = sizeof(ngx_http_upstream_chash_points_t)
           - sizeof(ngx_http_upstream_chash_point_t)
           + sizeof(ngx_http_upstream_chash_point_t) * npoints;

    points = ngx_alloc(size, ngx_cycle->log);
    if (points == NULL) {
        lua_pushnil(L);
        lua_pushliteral(L, "points alloc fail");
        return 2;
    }

    if (ngx_http_lua_dynamic_upstream_register_owned_allocation(points,
            ngx_http_lua_dynamic_upstream_free_plain_allocation)
        != NGX_OK)
    {
        ngx_free(points);
        lua_pushnil(L);
        lua_pushliteral(L, "points alloc fail");
        return 2;
    }

    points->number = 0;

    for (peer = peers->peer; peer; peer = peer->next) {
        ngx_http_upstream_consistent_hash(peer, points);
    }

    if (points->number > 1) {
        ngx_qsort(points->point,
                  points->number,
                  sizeof(ngx_http_upstream_chash_point_t),
                  ngx_http_upstream_chash_cmp_points);

        for (i = 0, j = 1; j < points->number; j++) {
            if (points->point[i].hash != points->point[j].hash) {
                points->point[++i] = points->point[j];
            }
        }

        points->number = i + 1;
    }

    *points_out = points;
    return 0;
}


static void
ngx_http_lua_dynamic_upstream_replace_consistent_hash_points(
    ngx_http_upstream_srv_conf_t *uscf,
    ngx_http_upstream_chash_points_t *points)
{
    ngx_http_upstream_hash_srv_conf_t   *hcf;
    ngx_http_upstream_chash_points_t    *old_points;

    hcf = ngx_http_conf_upstream_srv_conf(uscf, ngx_http_upstream_hash_module);
    if (hcf == NULL || hcf->points == NULL || points == NULL) {
        return;
    }

    old_points = hcf->points;
    hcf->points = points;
    ngx_http_lua_dynamic_upstream_release_owned_allocation(old_points);
}

#endif


#if (NGX_HTTP_LUA_DYNAMIC_UPSTREAM_LEAST_CONN)

static int 
ngx_http_lua_dynamic_upstream_least_conn_init(lua_State * L, 
                     ngx_http_upstream_srv_conf_t *uscf, ngx_uint_t is_backup)
{
    ngx_http_upstream_rr_peers_t          *peers;
    ngx_http_upstream_least_conn_conf_t   *lcf;
    ngx_uint_t                            *conns, n, pos;
    size_t                                 old_size, new_size;


    lcf = ngx_http_conf_upstream_srv_conf(uscf, ngx_http_upstream_least_conn_module);
    if(lcf->conns == NULL) {
        return 0;   
    }

    peers = uscf->peer.data;
    n = peers->number;
    n += peers->next ? peers->next->number : 0;
    new_size = sizeof(ngx_uint_t) * n;
    old_size = new_size - sizeof(ngx_uint_t);

    conns = ngx_prealloc(ngx_cycle->pool, lcf->conns, old_size, new_size, 0);
    if (conns == NULL ) {
        lua_pushnil(L);
        lua_pushliteral(L, "conns prealloc fail\n");
        return 2;
    }

    if (is_backup) {
        pos = peers->number + peers->next->number - 1;
    } else {
        pos = peers->number - 1;
    }

    conns[pos] = 0;
    lcf->conns = conns;

    return 0;
}


static int
ngx_http_lua_dynamic_upstream_remover_peer_least_conn(lua_State * L,
    ngx_http_upstream_srv_conf_t *us, ngx_uint_t pos, ngx_uint_t is_backup)
{
    ngx_http_upstream_least_conn_conf_t     *lcf;
    ngx_uint_t                              *conns;
    ngx_http_upstream_rr_peers_t            *peers;
    ngx_uint_t                               i, n, offset;
    size_t                                   old_size, new_size;


    peers = us->peer.data;

    lcf = ngx_http_conf_upstream_srv_conf(us, ngx_http_upstream_least_conn_module);

    if(lcf->conns == NULL) {
        return 0;   
    }

    n = peers->number;
    n += peers->next ? peers->next->number : 0;
    offset = is_backup ? peers->number + pos : pos;

    for (i = offset; i < n; i++) {
        lcf->conns[i] = lcf->conns[i + 1];
    }

    new_size = sizeof(ngx_uint_t) * n;
    old_size = new_size + sizeof(ngx_uint_t);

    conns = ngx_prealloc(ngx_cycle->pool, lcf->conns, old_size, new_size, 0);
    if (conns == NULL) {
        lua_pushnil(L);
        lua_pushliteral(L, "conns realloc fail");
        return 2;
    }

    lcf->conns = conns;

    return 0;
}


#endif

static void
ngx_http_lua_dynamic_upstream_init_peer(ngx_http_upstream_rr_peer_t *peer,
    ngx_http_upstream_server_t *us)
{
    ngx_memzero(peer, sizeof(ngx_http_upstream_rr_peer_t));
    peer->sockaddr = us->addrs->sockaddr;
    peer->socklen = us->addrs->socklen;
    peer->name = us->addrs->name;
    peer->server = us->name;
    peer->weight = us->weight;
    peer->effective_weight = us->weight;
    peer->current_weight = 0;
    peer->max_conns = us->max_conns;
    peer->max_fails = us->max_fails;
    peer->fail_timeout = us->fail_timeout;
    peer->slow_start = us->slow_start;
    peer->down = us->down;
    peer->next = NULL;
}


static ngx_http_upstream_rr_peers_t *
ngx_http_lua_dynamic_upstream_clone_peers(ngx_http_upstream_rr_peers_t *src,
    ngx_http_upstream_rr_peer_t *add, ngx_http_upstream_rr_peer_t *remove_target,
    ngx_int_t *removed_weight, ngx_uint_t *removed_down)
{
    ngx_uint_t                           i, n, skip;
    ngx_http_upstream_rr_peer_t         *old_peer, *new_peer, **peerp;
    ngx_http_upstream_rr_peers_t        *dst;

    n = src ? src->number : 0;
    skip = 0;

    if (remove_target != NULL) {
        for (old_peer = src ? src->peer : NULL; old_peer;
             old_peer = old_peer->next)
        {
            if (old_peer == remove_target) {
                skip = 1;
                if (removed_weight) {
                    *removed_weight = old_peer->weight;
                }
                if (removed_down) {
                    *removed_down = old_peer->down;
                }
                break;
            }
        }

        if (!skip) {
            return NULL;
        }

        n--;
    }

    if (add != NULL) {
        n++;
    }

    new_peer = NULL;

    if (n != 0) {
        dst = ngx_http_lua_dynamic_upstream_alloc_dynamic_peers(n);
    } else {
        dst = ngx_http_lua_dynamic_upstream_alloc_dynamic_peers(0);
    }

    if (dst == NULL) {
        return NULL;
    }

    if (n != 0) {
        new_peer = ngx_http_lua_dynamic_upstream_dynamic_peers_storage(dst);
    }

    if (src) {
        *dst = *src;
    }

    dst->number = n;
    dst->total_weight = 0;
    dst->tries = 0;
    dst->peer = NULL;
    peerp = &dst->peer;
    i = 0;

    if (n != 0) {
        for (old_peer = src ? src->peer : NULL; old_peer;
             old_peer = old_peer->next)
        {
            if (remove_target != NULL && old_peer == remove_target) {
                continue;
            }

            new_peer[i] = *old_peer;
            new_peer[i].next = NULL;
            *peerp = &new_peer[i];
            peerp = &new_peer[i].next;

            dst->total_weight += new_peer[i].weight;
            if (!new_peer[i].down) {
                dst->tries++;
            }

            i++;
        }

        if (add != NULL) {
            new_peer[i] = *add;
            new_peer[i].next = NULL;
            *peerp = &new_peer[i];

            dst->total_weight += new_peer[i].weight;
            if (!new_peer[i].down) {
                dst->tries++;
            }
        }
    }

    dst->single = (dst->number == 1);
    dst->weighted = (dst->total_weight != dst->number);

    return dst;
}


static void
ngx_http_lua_dynamic_upstream_delay_free_peers(ngx_http_upstream_rr_peers_t *peers,
    ngx_uint_t generation)
{
    if (peers == NULL) {
        return;
    }

    ngx_http_lua_dynamic_upstream_event_init(peers, generation);
}


/*
 * The function is add a server to back-end peers 
 * it's suitable for ip_hash round_robin least_conn,
 * hash the peer's weight ip port ... depends on
 * nginx.conf.   
*/
static int
ngx_http_lua_dynamic_upstream_add_peer(lua_State *L)
{
    ngx_http_upstream_server_t            *us;
    ngx_http_upstream_srv_conf_t          *uscf;
    ngx_http_upstream_rr_peer_t            peer;
    ngx_http_upstream_rr_peers_t          *peers;
    ngx_http_upstream_rr_peers_t          *backup;
    ngx_http_upstream_rr_peers_t          *new_peers;
    ngx_http_upstream_rr_peers_t          *new_backup;
    ngx_uint_t                             retire_generation;
    ngx_http_request_t                    *r;
    ngx_url_t                              u;
#if (NGX_HTTP_LUA_DYNAMIC_UPSTREAM_LEAST_CONN)
    ngx_uint_t                             is_backup;
    is_backup = 0;
#endif
#if (NGX_HTTP_LUA_DYNAMIC_UPSTREAM_CONSISTENT_HASH)
    ngx_http_upstream_chash_points_t      *points;
    points = NULL;
#endif

    new_peers = NULL;
    new_backup = NULL;
    backup = NULL;

    if (lua_gettop(L) != 2) {
        lua_pushnil(L);
        lua_pushliteral(L, "exactly two arguments expected");
        return 2;
    }

    r = ngx_http_lua_get_request(L);
    if (r == NULL) {
        lua_pushnil(L);
        lua_pushliteral(L, "no request object found");
        return 2;
    }

    ngx_memzero(&u, sizeof(ngx_url_t));
    u.url.data = (u_char *)luaL_checklstring(L, 2, &u.url.len);
    u.default_port = 80;

#if (NGX_DEBUG)
    ngx_log_debug1(NGX_LOG_DEBUG_HTTP, r->connection->log, 0,
                   "lua upstream add_peer params: %V", &u.url);
#endif

    uscf = ngx_http_lua_dynamic_upstream_check_peers(L, u, &us);
    if (uscf == NULL || us == NULL) {
        return 2;
    }

    peers = uscf->peer.data;

    if (peers == NULL) {
        lua_pushnil(L);
        lua_pushliteral(L, "upstream peers not initialized");
        return 2;
    }

    if (ngx_http_lua_dynamic_upstream_reject_zone(L, uscf) != NGX_OK) {
        return 2;
    }

    if (ngx_http_lua_dynamic_upstream_is_random(uscf)) {
        lua_pushnil(L);
        lua_pushliteral(L, "upstream random is not supported");
        return 2;
    }

    if (us->naddrs != 1) {
        lua_pushnil(L);
        lua_pushliteral(L, "server must resolve to exactly one address");
        return 2;
    }

    ngx_http_lua_dynamic_upstream_init_peer(&peer, us);

    ngx_http_upstream_rr_peers_wlock(peers);

    if (!us->backup) {
        if (ngx_http_lua_dynamic_upstream_exist_peer(peers, u) == 1) {
            ngx_http_upstream_rr_peers_unlock(peers);
            lua_pushnil(L);
            lua_pushliteral(L, "peer already exists");
            return 2;
        }

        new_peers = ngx_http_lua_dynamic_upstream_clone_peers(peers, &peer, NULL,
                                                      NULL, NULL);
        if (new_peers == NULL) {
            ngx_http_upstream_rr_peers_unlock(peers);
            lua_pushnil(L);
            lua_pushliteral(L, "peers pcalloc fail");
            return 2;
        }

        new_peers->next = peers->next;
        if (new_peers->next) {
            new_peers->single = 0;
        }

#if (NGX_HTTP_LUA_DYNAMIC_UPSTREAM_LEAST_CONN)
        is_backup = 0;
#endif

    } else {
        backup = peers->next;

        if (backup != NULL && ngx_http_lua_dynamic_upstream_exist_peer(backup, u) == 1)
        {
            ngx_http_upstream_rr_peers_unlock(peers);
            lua_pushnil(L);
            lua_pushliteral(L, "backup peer already exists");
            return 2;
        }

        if (backup == NULL) {
            new_backup = ngx_http_lua_dynamic_upstream_clone_peers(NULL, &peer, NULL,
                                                           NULL, NULL);
            if (new_backup) {
                new_backup->name = peers->name;
                new_backup->next = NULL;
            }

        } else {
            new_backup = ngx_http_lua_dynamic_upstream_clone_peers(backup, &peer, NULL,
                                                           NULL, NULL);
        }

        if (new_backup == NULL) {
            ngx_http_upstream_rr_peers_unlock(peers);
            lua_pushnil(L);
            lua_pushliteral(L, "backup pcalloc fail");
            return 2;
        }

        new_peers = ngx_http_lua_dynamic_upstream_clone_peers(peers, NULL, NULL, NULL,
                                                      NULL);
        if (new_peers == NULL) {
            ngx_http_upstream_rr_peers_unlock(peers);
            ngx_http_lua_dynamic_upstream_release_owned_allocation(new_backup);
            lua_pushnil(L);
            lua_pushliteral(L, "peers pcalloc fail");
            return 2;
        }

        new_peers->next = new_backup;
        new_peers->single = 0;
        new_backup->single = 0;

#if (NGX_HTTP_LUA_DYNAMIC_UPSTREAM_LEAST_CONN)
        is_backup = 1;
#endif
    }

#if (NGX_HTTP_LUA_DYNAMIC_UPSTREAM_CONSISTENT_HASH)
    if (ngx_http_lua_dynamic_upstream_build_consistent_hash_points(L, uscf, new_peers,
            &points))
    {
        ngx_http_upstream_rr_peers_unlock(peers);
        if (new_backup != NULL) {
            ngx_http_lua_dynamic_upstream_release_owned_allocation(new_backup);
        }
        if (new_peers != NULL) {
            ngx_http_lua_dynamic_upstream_release_owned_allocation(new_peers);
        }
        return 2;
    }
#endif

    retire_generation = ngx_http_lua_dynamic_upstream_begin_retire_generation();
    uscf->peer.data = new_peers;
    ngx_http_upstream_rr_peers_unlock(peers);

#if (NGX_HTTP_LUA_DYNAMIC_UPSTREAM_CONSISTENT_HASH)
    ngx_http_lua_dynamic_upstream_replace_consistent_hash_points(uscf, points);
#endif

    if (!us->backup) {
        ngx_http_lua_dynamic_upstream_delay_free_peers(peers, retire_generation);

    } else {
        ngx_http_lua_dynamic_upstream_delay_free_peers(backup, retire_generation);
        ngx_http_lua_dynamic_upstream_delay_free_peers(peers, retire_generation);
    }

#if (NGX_HTTP_LUA_DYNAMIC_UPSTREAM_LEAST_CONN)
    if (ngx_http_lua_dynamic_upstream_least_conn_init(L, uscf, is_backup))
    {
        return 2;
    }
#endif

    lua_pushboolean(L, 1);
    return 1;
}

/*
 * The function is remove server from back-end peers. if 
 * the server is not find and return error and notes the 
 * server is not find. now suitable for round_robin or
 * ip_hash least_conn hash. 
*/
static int
ngx_http_lua_dynamic_upstream_remove_peer(lua_State * L)
{
#if (NGX_HTTP_LUA_DYNAMIC_UPSTREAM_LEAST_CONN)
    ngx_uint_t                               i;
#endif
    ngx_uint_t                               flag;
    ngx_str_t                                host;
    ngx_http_upstream_rr_peers_t            *peers;
    ngx_http_upstream_rr_peers_t            *backup;
    ngx_http_upstream_rr_peers_t            *target_peers;
    ngx_http_upstream_rr_peer_t             *target_peer;
    ngx_http_upstream_rr_peers_t            *new_peers;
    ngx_http_upstream_rr_peers_t            *new_backup;
#if (NGX_HTTP_LUA_DYNAMIC_UPSTREAM_LEAST_CONN)
    ngx_http_upstream_rr_peer_t             *scan;
#endif
    ngx_http_upstream_srv_conf_t            *uscf;
    ngx_http_request_t                      *r;
    ngx_url_t                                u;
    ngx_uint_t                               retire_generation;
    ngx_int_t                                removed_weight = 0;
    ngx_uint_t                               removed_down = 0;
    int                                      by_id_mode;
    ngx_int_t                                target_id = 0;
    ngx_uint_t                               target_is_backup = 0;
#if (NGX_HTTP_LUA_DYNAMIC_UPSTREAM_CONSISTENT_HASH)
    ngx_http_upstream_chash_points_t        *points;
    points = NULL;
#endif

    new_peers = NULL;
    new_backup = NULL;
    backup = NULL;

    if (lua_gettop(L) != 2 && lua_gettop(L) != 3) {
        return luaL_error(L, "2 or 3 arguments expected: (upstream, ip:port) OR (upstream, is_backup, peer_id)");
    }

    by_id_mode = (lua_gettop(L) == 3);

    r = ngx_http_lua_get_request(L);
    if (r == NULL) {
        lua_pushnil(L);
        lua_pushliteral(L, "no request object found");
        return 2;
    }

    host.data = (u_char *) luaL_checklstring(L, 1, &host.len);

    ngx_memzero(&u, sizeof (ngx_url_t));

    if (by_id_mode) {
        target_is_backup = lua_toboolean(L, 2) ? 1 : 0;
        target_id = (ngx_int_t) luaL_checkinteger(L, 3);
        if (target_id < 0) {
            lua_pushnil(L);
            lua_pushliteral(L, "peer_id must be greater than or equal to 0");
            return 2;
        }
    } else {
        u.url.data = (u_char *) luaL_checklstring(L, 2, &u.url.len);
        u.default_port = 80;
    }

    uscf = ngx_http_lua_dynamic_upstream_find_upstream(L, &host);
    if (uscf == NULL) {
        lua_pushnil(L);
        lua_pushliteral(L, "upstream not found");
        return 2;
    }

    peers = uscf->peer.data;
    if (peers == NULL) {
        lua_pushnil(L);
        lua_pushliteral(L, "peers not initialized");
        return 2;
    }

    if (ngx_http_lua_dynamic_upstream_reject_zone(L, uscf) != NGX_OK) {
        return 2;
    }

    if (ngx_http_lua_dynamic_upstream_is_random(uscf)) {
        lua_pushnil(L);
        lua_pushliteral(L, "upstream random is not supported");
        return 2;
    }

    backup = peers->next;
    flag = 0;
    target_peer = NULL;
    target_peers = NULL;

    ngx_http_upstream_rr_peers_wlock(peers);

    if (by_id_mode) {
        target_peers = target_is_backup ? backup : peers;
        if (target_peers == NULL) {
            ngx_http_upstream_rr_peers_unlock(peers);
            lua_pushnil(L);
            lua_pushliteral(L, "no peers in target list");
            return 2;
        }

        target_peer = ngx_http_lua_dynamic_upstream_find_peer_by_id(L,
                          target_peers, (int) target_id);
        if (target_peer == NULL) {
            ngx_http_upstream_rr_peers_unlock(peers);
            return 2;
        }

        flag = target_is_backup ? 1 : 0;

    } else {
        target_peer = ngx_http_lua_dynamic_upstream_find_peer_by_name(peers, u);
        if (target_peer != NULL) {
            target_peers = peers;

        } else if (backup != NULL) {
            target_peer = ngx_http_lua_dynamic_upstream_find_peer_by_name(backup, u);
            if (target_peer != NULL) {
                target_peers = backup;
                flag = 1;
            }
        }

        if (target_peer == NULL) {
            ngx_http_upstream_rr_peers_unlock(peers);
            lua_pushnil(L);
            lua_pushliteral(L, "peer not found");
            return 2;
        }
    }

    if (target_peers->number <= 1) {
        ngx_http_upstream_rr_peers_unlock(peers);
        lua_pushnil(L);
        lua_pushliteral(L, "last peer cannot be removed");
        return 2;
    }

#if (NGX_HTTP_LUA_DYNAMIC_UPSTREAM_LEAST_CONN)
    i = 0;
    for (scan = target_peers->peer; scan; scan = scan->next) {
        if (scan == target_peer) {
            break;
        }
        i++;
    }
#endif

    if (flag == 0) {
        new_peers = ngx_http_lua_dynamic_upstream_clone_peers(peers, NULL,
                                                      target_peer,
                                                      &removed_weight,
                                                      &removed_down);
        if (new_peers == NULL) {
            ngx_http_upstream_rr_peers_unlock(peers);
            lua_pushnil(L);
            lua_pushliteral(L, "alloc failed");
            return 2;
        }

        new_peers->next = peers->next;
        if (new_peers->next) {
            new_peers->single = 0;
        }

    } else {
        new_backup = ngx_http_lua_dynamic_upstream_clone_peers(backup, NULL,
                                                       target_peer,
                                                       &removed_weight,
                                                       &removed_down);
        if (new_backup == NULL) {
            ngx_http_upstream_rr_peers_unlock(peers);
            lua_pushnil(L);
            lua_pushliteral(L, "alloc failed");
            return 2;
        }

        new_peers = ngx_http_lua_dynamic_upstream_clone_peers(peers, NULL, NULL, NULL,
                                                      NULL);
        if (new_peers == NULL) {
            ngx_http_upstream_rr_peers_unlock(peers);
            ngx_http_lua_dynamic_upstream_release_owned_allocation(new_backup);
            lua_pushnil(L);
            lua_pushliteral(L, "alloc failed");
            return 2;
        }

        new_peers->next = new_backup;
        new_peers->single = 0;
        new_backup->single = 0;
    }

#if (NGX_HTTP_LUA_DYNAMIC_UPSTREAM_CONSISTENT_HASH)
    if (ngx_http_lua_dynamic_upstream_build_consistent_hash_points(L, uscf, new_peers,
            &points))
    {
        ngx_http_upstream_rr_peers_unlock(peers);
        if (new_backup != NULL) {
            ngx_http_lua_dynamic_upstream_release_owned_allocation(new_backup);
        }
        if (new_peers != NULL) {
            ngx_http_lua_dynamic_upstream_release_owned_allocation(new_peers);
        }
        return 2;
    }
#endif

    retire_generation = ngx_http_lua_dynamic_upstream_begin_retire_generation();
    uscf->peer.data = new_peers;
    ngx_http_upstream_rr_peers_unlock(peers);

#if (NGX_HTTP_LUA_DYNAMIC_UPSTREAM_CONSISTENT_HASH)
    ngx_http_lua_dynamic_upstream_replace_consistent_hash_points(uscf, points);
#endif

    if (flag == 0) {
        ngx_http_lua_dynamic_upstream_delay_free_peers(peers, retire_generation);

    } else {
        ngx_http_lua_dynamic_upstream_delay_free_peers(backup, retire_generation);
        ngx_http_lua_dynamic_upstream_delay_free_peers(peers, retire_generation);
    }

#if (NGX_HTTP_LUA_DYNAMIC_UPSTREAM_LEAST_CONN)
    if (ngx_http_lua_dynamic_upstream_remover_peer_least_conn(L, uscf, i, flag)) {
        return 2;
    }
#endif

    lua_pushboolean(L, 1);
    return 1;
}


/*
 * The function is check upstream whether there is
 * such a u.url.data,if exist return srv_conf_t structure
 * else return NULL.
*/
static ngx_http_upstream_srv_conf_t *
ngx_http_lua_dynamic_upstream_check_peers(lua_State * L, ngx_url_t u,
                                              ngx_http_upstream_server_t ** srv)
{
    ngx_http_upstream_srv_conf_t               *uscf;
    ngx_str_t                                   host;

    if (lua_gettop(L) != 2) {
        lua_pushnil(L);
        lua_pushliteral(L, "exactly two arguments expected");
        return NULL;
    }

    ngx_memzero(&host, sizeof(ngx_str_t));
    host.data = (u_char *) luaL_checklstring(L, 1, &host.len);

    uscf = ngx_http_lua_dynamic_upstream_find_upstream(L, &host);
    if (uscf == NULL) {
        lua_pushnil(L);
        lua_pushliteral(L, "upstream not found");
        return NULL;
    }

    if (ngx_http_lua_dynamic_upstream_reject_zone(L, uscf) != NGX_OK) {
        return NULL;
    }

    *srv = ngx_http_lua_dynamic_upstream_compare_server(uscf, u);
    if (*srv == NULL) {
        lua_pushnil(L);
        lua_pushliteral(L, "peer not found in servers");
        return NULL;
    }

    return uscf;
}


/*
 * The function is check current peers whether exists
 * a peer  such a u.url.data if exists and return 1,
 * else return 0.
 *
*/
static int
ngx_http_lua_dynamic_upstream_exist_peer(ngx_http_upstream_rr_peers_t * peers, ngx_url_t u)
{
    size_t                              len;
    ngx_http_upstream_rr_peer_t        *peer;

    for (peer = peers ? peers->peer : NULL; peer; peer = peer->next) {
        len = peer->name.len;
        if (len == u.url.len
            && ngx_memcmp(u.url.data, peer->name.data, u.url.len) == 0) {
            return 1;
        }
    }

    return 0;
}


static ngx_http_upstream_rr_peer_t *
ngx_http_lua_dynamic_upstream_find_peer_by_name(
    ngx_http_upstream_rr_peers_t *peers, ngx_url_t u)
{
    ngx_http_upstream_rr_peer_t        *peer;

    for (peer = peers ? peers->peer : NULL; peer; peer = peer->next) {
        if (peer->name.len == u.url.len
            && ngx_memcmp(u.url.data, peer->name.data, u.url.len) == 0)
        {
            return peer;
        }
    }

    return NULL;
}


#if (NGX_HTTP_LUA_DYNAMIC_UPSTREAM_LEAST_CONN)

/*
 * The function copy from tengine-2.1.0 core/ngx_palloc.c.
 *
 */
static void *
ngx_prealloc(ngx_pool_t *pool, void *p, size_t old_size, size_t new_size, ngx_uint_t flag)  
{
    void                *new;
    ngx_pool_t          *node;

    if (p == NULL) {
        return ngx_palloc(pool, new_size);
    }

    if (new_size == 0) { 
        if ((u_char *) p + old_size == pool->d.last) {
            pool->d.last = p;
        } else {
            ngx_pfree(pool, p);
        }

        return NULL;
    }

    if (old_size <= pool->max) {
        for (node = pool; node; node = node->d.next) {
            if ((u_char *)p + old_size == node->d.last
                && (u_char *)p + new_size <= node->d.end) {
                node->d.last = (u_char *)p + new_size;
                return p;
            }
        }
    }

    if (new_size <= old_size) {
        return p;
    }

    new = ngx_palloc(pool, new_size);
    if (new == NULL) {
        return NULL;
    }

    ngx_memcpy(new, p, old_size);

    if (flag) {
        ngx_pfree(pool, p);
    } else {
        ngx_pfree(pool, p);
    }

    return new;
}
#endif


static int
ngx_http_lua_dynamic_upstream_get_upstreams(lua_State * L)
{
    ngx_uint_t                            i;
    ngx_http_upstream_srv_conf_t        **uscfp, *uscf;
    ngx_http_upstream_main_conf_t        *umcf;

    if (lua_gettop(L) != 0) {
        return luaL_error(L, "no argument expected");
    }

    umcf = ngx_http_lua_dynamic_upstream_get_upstream_main_conf(L);
    uscfp = umcf->upstreams.elts;

    lua_createtable(L, umcf->upstreams.nelts, 0);

    for (i = 0; i < umcf->upstreams.nelts; i++) {

        uscf = uscfp[i];

        lua_pushlstring(L, (char *) uscf->host.data, uscf->host.len);
        if (uscf->port) {
            lua_pushfstring(L, ":%d", (int) uscf->port);
            lua_concat(L, 2);

            /* XXX maybe we should also take "default_port" into account
             * here? */
        }

        lua_rawseti(L, -2, i + 1);
    }

    return 1;
}


static int
ngx_http_lua_dynamic_upstream_get_servers(lua_State * L)
{
    ngx_str_t                             host;
    ngx_uint_t                            i, j, n;
    ngx_http_upstream_server_t           *server;
    ngx_http_upstream_srv_conf_t         *us;

    if (lua_gettop(L) != 1) {
        return luaL_error(L, "exactly one argument expected");
    }

    host.data = (u_char *) luaL_checklstring(L, 1, &host.len);

    us = ngx_http_lua_dynamic_upstream_find_upstream(L, &host);
    if (us == NULL) {
        lua_pushnil(L);
        lua_pushliteral(L, "upstream not found");
        return 2;
    }

    if (us->servers == NULL || us->servers->nelts == 0) {
        lua_newtable(L);
        return 1;
    }

    server = us->servers->elts;

    lua_createtable(L, us->servers->nelts, 0);

    for (i = 0; i < us->servers->nelts; i++) {

        n = 6;

        if (server[i].backup) {
            n++;
        }

        if (server[i].down) {
            n++;
        }

        lua_createtable(L, 0, n);

        if (server[i].name.len) {
            lua_pushliteral(L, "name");
            lua_pushlstring(L, (char *) server[i].name.data, server[i].name.len);
            lua_rawset(L, -3);
        }

        lua_pushliteral(L, "addr");

        if (server[i].naddrs == 1) {
            lua_pushlstring(L, (char *) server[i].addrs->name.data,
                            server[i].addrs->name.len);

        } else {
            lua_createtable(L, server[i].naddrs, 0);

            for (j = 0; j < server[i].naddrs; j++) {
                lua_pushlstring(L, (char *) server[i].addrs[j].name.data,
                                server[i].addrs[j].name.len);
                lua_rawseti(L, -2, j + 1);
            }
        }

        lua_rawset(L, -3);

        lua_pushliteral(L, "weight");
        lua_pushinteger(L, (lua_Integer) server[i].weight);
        lua_rawset(L, -3);

        lua_pushliteral(L, "max_fails");
        lua_pushinteger(L, (lua_Integer) server[i].max_fails);
        lua_rawset(L, -3);

        lua_pushliteral(L, "fail_timeout");
        lua_pushinteger(L, (lua_Integer) server[i].fail_timeout);
        lua_rawset(L, -3);

        lua_pushliteral(L, "max_conns");
        lua_pushinteger(L, (lua_Integer) server[i].max_conns);
        lua_rawset(L, -3);

        if (server[i].backup) {
            lua_pushliteral(L, "backup");
            lua_pushboolean(L, 1);
            lua_rawset(L, -3);
        }

        if (server[i].down) {
            lua_pushliteral(L, "down");
            lua_pushboolean(L, 1);
            lua_rawset(L, -3);
        }

        lua_rawseti(L, -2, i + 1);
    }

    return 1;
}


static int
ngx_http_lua_dynamic_upstream_get_primary_peers(lua_State * L)
{
    ngx_str_t                             host;
    ngx_uint_t                            i;
    ngx_http_upstream_rr_peer_t          *peer;
    ngx_http_upstream_rr_peers_t         *peers;
    ngx_http_upstream_srv_conf_t         *us;

    if (lua_gettop(L) != 1) {
        return luaL_error(L, "exactly one argument expected");
    }

    host.data = (u_char *) luaL_checklstring(L, 1, &host.len);

    us = ngx_http_lua_dynamic_upstream_find_upstream(L, &host);
    if (us == NULL) {
        lua_pushnil(L);
        lua_pushliteral(L, "upstream not found");
        return 2;
    }

    peers = us->peer.data;

    if (peers == NULL) {
        lua_pushnil(L);
        lua_pushliteral(L, "no peer data");
        return 2;
    }

    ngx_http_upstream_rr_peers_rlock(peers);

    lua_createtable(L, peers->number, 0);

    i = 0;

    for (peer = peers->peer; peer; peer = peer->next) {
        ngx_http_lua_get_peer(L, peer, i);
        lua_rawseti(L, -2, i + 1);
        i++;
    }

    ngx_http_upstream_rr_peers_unlock(peers);

    return 1;
}


static int
ngx_http_lua_dynamic_upstream_get_backup_peers(lua_State * L)
{
    ngx_str_t                             host;
    ngx_uint_t                            i;
    ngx_http_upstream_rr_peer_t          *peer;
    ngx_http_upstream_rr_peers_t         *peers;
    ngx_http_upstream_srv_conf_t         *us;

    if (lua_gettop(L) != 1) {
        return luaL_error(L, "exactly one argument expected");
    }

    host.data = (u_char *) luaL_checklstring(L, 1, &host.len);

    us = ngx_http_lua_dynamic_upstream_find_upstream(L, &host);
    if (us == NULL) {
        lua_pushnil(L);
        lua_pushliteral(L, "upstream not found");
        return 2;
    }

    peers = us->peer.data;

    if (peers == NULL) {
        lua_pushnil(L);
        lua_pushliteral(L, "no peer data");
        return 2;
    }

    peers = peers->next;
    if (peers == NULL) {
        lua_newtable(L);
        return 1;
    }

    ngx_http_upstream_rr_peers_rlock(peers);

    lua_createtable(L, peers->number, 0);

    i = 0;

    for (peer = peers->peer; peer; peer = peer->next) {
        ngx_http_lua_get_peer(L, peer, i);
        lua_rawseti(L, -2, i + 1);
        i++;
    }

    ngx_http_upstream_rr_peers_unlock(peers);

    return 1;
}


static int
ngx_http_lua_dynamic_upstream_set_peer_down(lua_State * L)
{
    int                                   id;
    ngx_uint_t                            down;
    ngx_http_upstream_rr_peer_t          *peer;
    ngx_http_upstream_rr_peers_t         *peers;

    if (lua_gettop(L) != 4) {
        return luaL_error(L, "exactly 4 arguments expected");
    }

    peers = ngx_http_lua_dynamic_upstream_get_peers(L);
    if (peers == NULL) {
        return 2;
    }

    id = luaL_checkint(L, 3);

    ngx_http_upstream_rr_peers_wlock(peers);

    peer = ngx_http_lua_dynamic_upstream_find_peer_by_id(L, peers, id);
    if (peer == NULL) {
        ngx_http_upstream_rr_peers_unlock(peers);
        return 2;
    }

    down = lua_toboolean(L, 4);
    if (peer->down != down) {
        if (down) {
            if (peers->tries) {
                peers->tries--;
            }

        } else {
            peers->tries++;
        }
    }

    peer->down = down;

    if (!peer->down) {
        peer->fails = 0;
    }

    ngx_http_upstream_rr_peers_unlock(peers);

    lua_pushboolean(L, 1);
    return 1;
}


static ngx_http_upstream_rr_peers_t *
ngx_http_lua_dynamic_upstream_get_peers(lua_State *L)
{
    int                                   backup;
    ngx_str_t                             host;
    ngx_http_upstream_srv_conf_t         *us;
    ngx_http_upstream_rr_peers_t         *peers;

    host.data = (u_char *) luaL_checklstring(L, 1, &host.len);

    us = ngx_http_lua_dynamic_upstream_find_upstream(L, &host);
    if (us == NULL) {
        lua_pushnil(L);
        lua_pushliteral(L, "upstream not found");
        return NULL;
    }

    peers = us->peer.data;

    if (peers == NULL) {
        lua_pushnil(L);
        lua_pushliteral(L, "no peer data");
        return NULL;
    }

    if (ngx_http_lua_dynamic_upstream_reject_zone(L, us) != NGX_OK) {
        return NULL;
    }

    backup = lua_toboolean(L, 2);
    if (backup) {
        peers = peers->next;
    }

    if (peers == NULL) {
        lua_pushnil(L);
        lua_pushliteral(L, "no backup peers");
        return NULL;
    }

    return peers;
}


static ngx_http_upstream_rr_peer_t *
ngx_http_lua_dynamic_upstream_find_peer_by_id(lua_State *L,
    ngx_http_upstream_rr_peers_t *peers, int id)
{
    ngx_uint_t                            i;
    ngx_http_upstream_rr_peer_t          *peer;

    i = 0;

    for (peer = peers->peer; peer; peer = peer->next) {
        if ((int) i == id) {
            return peer;
        }

        i++;
    }

    lua_pushnil(L);
    lua_pushliteral(L, "bad peer id");
    return NULL;
}



static int
ngx_http_lua_get_peer(lua_State *L, ngx_http_upstream_rr_peer_t *peer,
    ngx_uint_t id)
{
    ngx_uint_t     n;

    n = 8;

    if (peer->down) {
        n++;
    }

    if (peer->accessed) {
        n++;
    }

    if (peer->checked) {
        n++;
    }

    lua_createtable(L, 0, n);

    lua_pushliteral(L, "id");
    lua_pushinteger(L, (lua_Integer) id);
    lua_rawset(L, -3);

    lua_pushliteral(L, "name");
    lua_pushlstring(L, (char *) peer->name.data, peer->name.len);
    lua_rawset(L, -3);

    lua_pushliteral(L, "weight");
    lua_pushinteger(L, (lua_Integer) peer->weight);
    lua_rawset(L, -3);

    lua_pushliteral(L, "conns");
    lua_pushinteger(L, (lua_Integer) peer->conns);
    lua_rawset(L, -3);

    lua_pushliteral(L, "max_conns");
    lua_pushinteger(L, (lua_Integer) peer->max_conns);
    lua_rawset(L, -3);

    lua_pushliteral(L, "current_weight");
    lua_pushinteger(L, (lua_Integer) peer->current_weight);
    lua_rawset(L, -3);

    lua_pushliteral(L, "effective_weight");
    lua_pushinteger(L, (lua_Integer) peer->effective_weight);
    lua_rawset(L, -3);

    lua_pushliteral(L, "fails");
    lua_pushinteger(L, (lua_Integer) peer->fails);
    lua_rawset(L, -3);

    lua_pushliteral(L, "max_fails");
    lua_pushinteger(L, (lua_Integer) peer->max_fails);
    lua_rawset(L, -3);

    lua_pushliteral(L, "fail_timeout");
    lua_pushinteger(L, (lua_Integer) peer->fail_timeout);
    lua_rawset(L, -3);

    if (peer->accessed) {
        lua_pushliteral(L, "accessed");
        lua_pushinteger(L, (lua_Integer) peer->accessed);
        lua_rawset(L, -3);
    }

    if (peer->checked) {
        lua_pushliteral(L, "checked");
        lua_pushinteger(L, (lua_Integer) peer->checked);
        lua_rawset(L, -3);
    }

    if (peer->down) {
        lua_pushliteral(L, "down");
        lua_pushboolean(L, 1);
        lua_rawset(L, -3);
    }

    return 0;
}


static ngx_http_upstream_main_conf_t *
ngx_http_lua_dynamic_upstream_get_upstream_main_conf(lua_State *L)
{
    ngx_http_request_t                   *r;

    r = ngx_http_lua_get_request(L);

    if (r == NULL) {
        return ngx_http_cycle_get_module_main_conf(ngx_cycle,
                                                   ngx_http_upstream_module);
    }

    return ngx_http_get_module_main_conf(r, ngx_http_upstream_module);
}


static ngx_http_upstream_srv_conf_t *
ngx_http_lua_dynamic_upstream_find_upstream(lua_State *L, ngx_str_t *host)
{
    u_char                               *port;
    size_t                                len;
    ngx_int_t                             n;
    ngx_uint_t                            i;
    ngx_http_upstream_srv_conf_t        **uscfp, *uscf;
    ngx_http_upstream_main_conf_t        *umcf;

    umcf = ngx_http_lua_dynamic_upstream_get_upstream_main_conf(L);
    uscfp = umcf->upstreams.elts;

    for (i = 0; i < umcf->upstreams.nelts; i++) {

        uscf = uscfp[i];

        if (uscf->host.len == host->len
            && ngx_memcmp(uscf->host.data, host->data, host->len) == 0) {
            return uscf;
        }
    }

    port = ngx_strlchr(host->data, host->data + host->len, ':');
    if (port) {
        port++;
        n = ngx_atoi(port, host->data + host->len - port);
        if (n < 1 || n > 65535) {
            return NULL;
        }

        /* try harder with port */

        len = port - host->data - 1;

        for (i = 0; i < umcf->upstreams.nelts; i++) {

            uscf = uscfp[i];

            if (uscf->port
                && uscf->port == n
                && uscf->host.len == len
                && ngx_memcmp(uscf->host.data, host->data, len) == 0) {
                return uscf;
            }
        }
    }

    return NULL;
}


static int
ngx_http_lua_dynamic_upstream_current_upstream_name(lua_State *L)
{
    ngx_http_request_t           *r;
    ngx_http_upstream_t          *us;
    ngx_http_upstream_conf_t     *ucf;
    ngx_http_upstream_srv_conf_t *uscf;

    r = ngx_http_lua_get_request(L);
    if (r == NULL) {
        return luaL_error(L, "no request object found");
    }

    us = r->upstream;
    if (us == NULL) {
        lua_pushnil(L);
        return 1;
    }

    ucf = us->conf;
    if (ucf == NULL) {
        return luaL_error(L, "no conf for upstream");
    }

    uscf = ucf->upstream;
    if (uscf == NULL) {
        return luaL_error(L, "no srv conf for upstream");
    }

    lua_pushlstring(L, (char *) uscf->host.data, uscf->host.len);

    if (uscf->port) {
        lua_pushfstring(L, ":%d", (int) uscf->port);
        lua_concat(L, 2);
    }

    return 1;
}
