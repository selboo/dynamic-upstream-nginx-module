# vim:set ft= ts=4 sw=4 et fdm=marker:

use Test::Nginx::Socket::Lua;

repeat_each(1);

plan tests => repeat_each() * (blocks() * 3);

no_long_string();
no_shuffle();

run_tests();

__DATA__

=== TEST 1: round_robin proxy traffic follows dynamic add/remove
--- http_config
    upstream alg_rr {
        server 127.0.0.1:21101;
        server 127.0.0.1:21102;
    }

    server {
        listen 127.0.0.1:21101;
        location / { return 200 "rr-old1\n"; }
    }

    server {
        listen 127.0.0.1:21102;
        location / { return 200 "rr-old2\n"; }
    }

    server {
        listen 127.0.0.1:21103;
        location / { return 200 "rr-new\n"; }
    }
--- config
    location = /proxy {
        proxy_pass http://alg_rr;
    }

    location = /t {
        content_by_lua_block {
            local upstream = require "ngx.dynamic_upstream"
            local new = "127.0.0.1:21103"
            local old1 = "127.0.0.1:21101"
            local old2 = "127.0.0.1:21102"

            assert(upstream.add_server("alg_rr", new, 1, 1, 10, false))
            assert(upstream.add_peer("alg_rr", new))
            assert(upstream.remove_peer("alg_rr", old1))
            assert(upstream.remove_server("alg_rr", old1))
            assert(upstream.remove_peer("alg_rr", old2))
            assert(upstream.remove_server("alg_rr", old2))

            local peers = upstream.get_primary_peers("alg_rr")
            local body = ngx.location.capture("/proxy").body:gsub("%s+$", "")

            ngx.say("count=", #peers)
            ngx.say("peer=", peers[1].name)
            ngx.say("body=", body)
        }
    }
--- request
GET /t
--- response_body
count=1
peer=127.0.0.1:21103
body=rr-new
--- no_error_log
[error]



=== TEST 2: hash proxy traffic follows dynamic add/remove
--- http_config
    upstream alg_hash_plain {
        hash $uri;
        server 127.0.0.1:21111;
        server 127.0.0.1:21112;
    }

    server {
        listen 127.0.0.1:21111;
        location / { return 200 "hash-old1\n"; }
    }

    server {
        listen 127.0.0.1:21112;
        location / { return 200 "hash-old2\n"; }
    }

    server {
        listen 127.0.0.1:21113;
        location / { return 200 "hash-new\n"; }
    }
--- config
    location = /proxy {
        proxy_pass http://alg_hash_plain;
    }

    location = /t {
        content_by_lua_block {
            local upstream = require "ngx.dynamic_upstream"
            local new = "127.0.0.1:21113"
            local old1 = "127.0.0.1:21111"
            local old2 = "127.0.0.1:21112"

            assert(upstream.add_server("alg_hash_plain", new, 1, 1, 10, false))
            assert(upstream.add_peer("alg_hash_plain", new))
            assert(upstream.remove_peer("alg_hash_plain", old1))
            assert(upstream.remove_server("alg_hash_plain", old1))
            assert(upstream.remove_peer("alg_hash_plain", old2))
            assert(upstream.remove_server("alg_hash_plain", old2))

            local peers = upstream.get_primary_peers("alg_hash_plain")
            local body = ngx.location.capture("/proxy").body:gsub("%s+$", "")

            ngx.say("count=", #peers)
            ngx.say("peer=", peers[1].name)
            ngx.say("body=", body)
        }
    }
--- request
GET /t
--- response_body
count=1
peer=127.0.0.1:21113
body=hash-new
--- no_error_log
[error]



=== TEST 3: ip_hash proxy traffic follows dynamic add/remove
--- http_config
    upstream alg_ip_hash {
        ip_hash;
        server 127.0.0.1:21121;
        server 127.0.0.1:21122;
    }

    server {
        listen 127.0.0.1:21121;
        location / { return 200 "ip-old1\n"; }
    }

    server {
        listen 127.0.0.1:21122;
        location / { return 200 "ip-old2\n"; }
    }

    server {
        listen 127.0.0.1:21123;
        location / { return 200 "ip-new\n"; }
    }
--- config
    location = /proxy {
        proxy_pass http://alg_ip_hash;
    }

    location = /t {
        content_by_lua_block {
            local upstream = require "ngx.dynamic_upstream"
            local new = "127.0.0.1:21123"
            local old1 = "127.0.0.1:21121"
            local old2 = "127.0.0.1:21122"

            assert(upstream.add_server("alg_ip_hash", new, 1, 1, 10, false))
            assert(upstream.add_peer("alg_ip_hash", new))
            assert(upstream.remove_peer("alg_ip_hash", old1))
            assert(upstream.remove_server("alg_ip_hash", old1))
            assert(upstream.remove_peer("alg_ip_hash", old2))
            assert(upstream.remove_server("alg_ip_hash", old2))

            local peers = upstream.get_primary_peers("alg_ip_hash")
            local body = ngx.location.capture("/proxy").body:gsub("%s+$", "")

            ngx.say("count=", #peers)
            ngx.say("peer=", peers[1].name)
            ngx.say("body=", body)
        }
    }
--- request
GET /t
--- response_body
count=1
peer=127.0.0.1:21123
body=ip-new
--- no_error_log
[error]



=== TEST 4: least_conn proxy traffic follows dynamic add/remove
--- http_config
    upstream alg_least_conn {
        least_conn;
        server 127.0.0.1:21131;
        server 127.0.0.1:21132;
    }

    server {
        listen 127.0.0.1:21131;
        location / { return 200 "lc-old1\n"; }
    }

    server {
        listen 127.0.0.1:21132;
        location / { return 200 "lc-old2\n"; }
    }

    server {
        listen 127.0.0.1:21133;
        location / { return 200 "lc-new\n"; }
    }
--- config
    location = /proxy {
        proxy_pass http://alg_least_conn;
    }

    location = /t {
        content_by_lua_block {
            local upstream = require "ngx.dynamic_upstream"
            local new = "127.0.0.1:21133"
            local old1 = "127.0.0.1:21131"
            local old2 = "127.0.0.1:21132"

            assert(upstream.add_server("alg_least_conn", new, 1, 1, 10, false))
            assert(upstream.add_peer("alg_least_conn", new))
            assert(upstream.remove_peer("alg_least_conn", old1))
            assert(upstream.remove_server("alg_least_conn", old1))
            assert(upstream.remove_peer("alg_least_conn", old2))
            assert(upstream.remove_server("alg_least_conn", old2))

            local peers = upstream.get_primary_peers("alg_least_conn")
            local body = ngx.location.capture("/proxy").body:gsub("%s+$", "")

            ngx.say("count=", #peers)
            ngx.say("peer=", peers[1].name)
            ngx.say("body=", body)
        }
    }
--- request
GET /t
--- response_body
count=1
peer=127.0.0.1:21133
body=lc-new
--- no_error_log
[error]



=== TEST 5: consistent hash proxy traffic remains available after dynamic add/remove
--- http_config
    upstream alg_consistent_hash {
        hash $uri consistent;
        server 127.0.0.1:21141;
        server 127.0.0.1:21142;
    }

    server {
        listen 127.0.0.1:21141;
        location / { return 200 "chash-old1\n"; }
    }

    server {
        listen 127.0.0.1:21142;
        location / { return 200 "chash-old2\n"; }
    }

    server {
        listen 127.0.0.1:21143;
        location / { return 200 "chash-new\n"; }
    }
--- config
    location /proxy/ {
        proxy_pass http://alg_consistent_hash;
    }

    location = /t {
        content_by_lua_block {
            local upstream = require "ngx.dynamic_upstream"
            local new = "127.0.0.1:21143"
            local old1 = "127.0.0.1:21141"
            local old2 = "127.0.0.1:21142"

            assert(upstream.add_server("alg_consistent_hash", new, 1, 1, 10, false))
            assert(upstream.add_peer("alg_consistent_hash", new))

            local seen_new = false
            for i = 1, 200 do
                local body = ngx.location.capture("/proxy/" .. i).body:gsub("%s+$", "")
                if body == "chash-new" then
                    seen_new = true
                    break
                end
            end

            assert(upstream.remove_peer("alg_consistent_hash", old1))
            assert(upstream.remove_server("alg_consistent_hash", old1))
            assert(upstream.remove_peer("alg_consistent_hash", old2))
            assert(upstream.remove_server("alg_consistent_hash", old2))

            local peers = upstream.get_primary_peers("alg_consistent_hash")
            local body = ngx.location.capture("/proxy/final").body:gsub("%s+$", "")

            ngx.say("seen_new=", seen_new)
            ngx.say("count=", #peers)
            ngx.say("peer=", peers[1].name)
            ngx.say("body=", body)
        }
    }
--- request
GET /t
--- response_body
seen_new=true
count=1
peer=127.0.0.1:21143
body=chash-new
--- no_error_log
[error]



=== TEST 6: random upstream rejects dynamic mutation
--- http_config
    upstream alg_random {
        random;
        server 127.0.0.1:21161;
        server 127.0.0.1:21162;
    }
--- config
    location = /t {
        content_by_lua_block {
            local upstream = require "ngx.dynamic_upstream"
            local ok, err = upstream.add_server("alg_random", "127.0.0.1:21163", 1, 1, 10, false)
            ngx.say("add_server=", tostring(ok), " err=", err)

            ok, err = upstream.add_peer("alg_random", "127.0.0.1:21161")
            ngx.say("add_peer=", tostring(ok), " err=", err)

            ok, err = upstream.remove_peer("alg_random", "127.0.0.1:21161")
            ngx.say("remove_peer=", tostring(ok), " err=", err)

            ok, err = upstream.remove_server("alg_random", "127.0.0.1:21161")
            ngx.say("remove_server=", tostring(ok), " err=", err)
        }
    }
--- request
GET /t
--- response_body
add_server=nil err=upstream random is not supported
add_peer=nil err=upstream random is not supported
remove_peer=nil err=upstream random is not supported
remove_server=nil err=upstream random is not supported
--- no_error_log
[error]



=== TEST 7: keepalive proxy traffic follows dynamic add/remove
--- http_config
    upstream alg_keepalive {
        server 127.0.0.1:21151;
        server 127.0.0.1:21152;
        keepalive 8;
    }

    server {
        listen 127.0.0.1:21151;
        location / { return 200 "ka-old1\n"; }
    }

    server {
        listen 127.0.0.1:21152;
        location / { return 200 "ka-old2\n"; }
    }

    server {
        listen 127.0.0.1:21153;
        location / { return 200 "ka-new\n"; }
    }
--- config
    location = /proxy {
        proxy_http_version 1.1;
        proxy_set_header Connection "";
        proxy_pass http://alg_keepalive;
    }

    location = /t {
        content_by_lua_block {
            local upstream = require "ngx.dynamic_upstream"
            local new = "127.0.0.1:21153"
            local old1 = "127.0.0.1:21151"
            local old2 = "127.0.0.1:21152"

            ngx.location.capture("/proxy")
            ngx.location.capture("/proxy")

            assert(upstream.add_server("alg_keepalive", new, 1, 1, 10, false))
            assert(upstream.add_peer("alg_keepalive", new))
            assert(upstream.remove_peer("alg_keepalive", old1))
            assert(upstream.remove_server("alg_keepalive", old1))
            assert(upstream.remove_peer("alg_keepalive", old2))
            assert(upstream.remove_server("alg_keepalive", old2))

            local peers = upstream.get_primary_peers("alg_keepalive")
            local first = ngx.location.capture("/proxy").body:gsub("%s+$", "")
            local second = ngx.location.capture("/proxy").body:gsub("%s+$", "")

            ngx.say("count=", #peers)
            ngx.say("peer=", peers[1].name)
            ngx.say("first=", first)
            ngx.say("second=", second)
        }
    }
--- request
GET /t
--- response_body
count=1
peer=127.0.0.1:21153
first=ka-new
second=ka-new
--- no_error_log
[error]



=== TEST 8: random set_peer_weight updates runtime traffic distribution
--- http_config
    upstream alg_random_weight {
        random;
        server 127.0.0.1:21171 weight=1;
        server 127.0.0.1:21172 weight=1;
    }

    server {
        listen 127.0.0.1:21171;
        location / { return 200 "rw-a\n"; }
    }

    server {
        listen 127.0.0.1:21172;
        location / { return 200 "rw-b\n"; }
    }
--- config
    location = /proxy {
        proxy_pass http://alg_random_weight;
    }

    location = /t {
        content_by_lua_block {
            local upstream = require "ngx.dynamic_upstream"

            local function sample(n)
                local a = 0
                local b = 0

                for i = 1, n do
                    local body = ngx.location.capture("/proxy?i=" .. i).body:gsub("%s+$", "")
                    if body == "rw-a" then
                        a = a + 1
                    elseif body == "rw-b" then
                        b = b + 1
                    else
                        error("unexpected body: " .. body)
                    end
                end

                return a, b
            end

            local before_a, before_b = sample(400)
            local weight, err = upstream.set_peer_weight("alg_random_weight", false, 0, 20)
            ngx.say("weight=", weight, " err=", tostring(err))

            local after_a, after_b = sample(400)
            ngx.say("before_a=", before_a)
            ngx.say("before_b=", before_b)
            ngx.say("before_balanced=", tostring(before_a > 100 and before_a < 300 and before_b > 100 and before_b < 300))
            ngx.say("after_a=", after_a)
            ngx.say("after_b=", after_b)
            ngx.say("after_shifted=", tostring(after_a > 320 and after_b < 80))
        }
    }
--- request
GET /t
--- response_body_like eval
qr/^weight=20 err=nil\nbefore_a=\d+\nbefore_b=\d+\nbefore_balanced=true\nafter_a=\d+\nafter_b=\d+\nafter_shifted=true\n$/
--- no_error_log
[error]



=== TEST 9: consistent hash set_peer_weight rebuilds hash ring
--- http_config
    upstream alg_consistent_weight {
        hash $uri consistent;
        server 127.0.0.1:21181 weight=1;
        server 127.0.0.1:21182 weight=1;
    }

    server {
        listen 127.0.0.1:21181;
        location / { return 200 "cw-a\n"; }
    }

    server {
        listen 127.0.0.1:21182;
        location / { return 200 "cw-b\n"; }
    }
--- config
    location /proxy/ {
        proxy_pass http://alg_consistent_weight;
    }

    location = /t {
        content_by_lua_block {
            local upstream = require "ngx.dynamic_upstream"

            local function sample(n)
                local a = 0
                local b = 0

                for i = 1, n do
                    local body = ngx.location.capture("/proxy/key-" .. i).body:gsub("%s+$", "")
                    if body == "cw-a" then
                        a = a + 1
                    elseif body == "cw-b" then
                        b = b + 1
                    else
                        error("unexpected body: " .. body)
                    end
                end

                return a, b
            end

            local before_a, before_b = sample(400)
            local weight, err = upstream.set_peer_weight("alg_consistent_weight", false, 0, 30)
            ngx.say("weight=", weight, " err=", tostring(err))

            local after_a, after_b = sample(400)
            ngx.say("before_a=", before_a)
            ngx.say("before_b=", before_b)
            ngx.say("before_seen_both=", tostring(before_a > 50 and before_b > 50))
            ngx.say("after_a=", after_a)
            ngx.say("after_b=", after_b)
            ngx.say("after_shifted=", tostring(after_a > before_a + 80 and after_a > 300 and after_b < 100))
        }
    }
--- request
GET /t
--- response_body_like eval
qr/^weight=30 err=nil\nbefore_a=\d+\nbefore_b=\d+\nbefore_seen_both=true\nafter_a=\d+\nafter_b=\d+\nafter_shifted=true\n$/
--- no_error_log
[error]
