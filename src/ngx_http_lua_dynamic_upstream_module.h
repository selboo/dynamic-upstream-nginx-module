#ifndef NGX_HTTP_LUA_DYNAMIC_UPSTREAM_MODULE_H
#define NGX_HTTP_LUA_DYNAMIC_UPSTREAM_MODULE_H

// the NGX_HTTP_LUA_DYNAMIC_UPSTREAM_LEAST_CONN define is support least_conn.
#define NGX_HTTP_LUA_DYNAMIC_UPSTREAM_LEAST_CONN        0
// the NGX_HTTP_LUA_DYNAMIC_UPSTREAM_CONSISTENT_HASH define is support hash.
#define NGX_HTTP_LUA_DYNAMIC_UPSTREAM_CONSISTENT_HASH   1


extern ngx_module_t ngx_http_upstream_random_module;


typedef struct {
    ngx_http_upstream_rr_peer_t          *peer;
    ngx_uint_t                            range;
} ngx_http_upstream_random_range_t;


typedef struct {
    ngx_uint_t                            two;
#if (NGX_HTTP_UPSTREAM_ZONE)
    ngx_uint_t                            config;
#endif
    ngx_http_upstream_random_range_t     *ranges;
} ngx_http_upstream_random_srv_conf_t;


#if (NGX_HTTP_LUA_DYNAMIC_UPSTREAM_LEAST_CONN)

//Mark the variable from ngx_http_upstream_least_conn_module.c file
extern ngx_module_t ngx_http_upstream_least_conn_module;


//Mark the struct from ngx_http_upstream_least_conn_module.c file
typedef struct {
    ngx_uint_t                        *conns;
} ngx_http_upstream_least_conn_conf_t;

#endif


#if (NGX_HTTP_LUA_DYNAMIC_UPSTREAM_CONSISTENT_HASH)

extern  ngx_module_t ngx_http_upstream_hash_module;


typedef struct {
    uint32_t                            hash;
    ngx_str_t                          *server;
} ngx_http_upstream_chash_point_t;


typedef struct {
    ngx_uint_t                          number;
    ngx_http_upstream_chash_point_t     point[1];
} ngx_http_upstream_chash_points_t;


typedef struct {
    ngx_http_complex_value_t            key;
#if (NGX_HTTP_UPSTREAM_ZONE)
    ngx_uint_t                          config;
#endif
    ngx_http_upstream_chash_points_t   *points;
} ngx_http_upstream_hash_srv_conf_t;


#endif

#endif
