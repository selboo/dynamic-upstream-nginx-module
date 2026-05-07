# vim:set ft= ts=4 sw=4 et fdm=marker:

use Test::Nginx::Socket::Lua;

repeat_each(1);
workers(2);

plan tests => repeat_each() * (blocks() * 3);

no_long_string();
no_shuffle();

my $bulk = "";
for my $u (1 .. 20) {
    $bulk .= "    upstream bulk$u {\n";
    for my $p (1 .. 20) {
        $bulk .= sprintf "        server 127.%d.1.%d:%d;\n", $u, $p, 12000 + $p;
    }
    for my $b (1 .. 5) {
        $bulk .= sprintf "        server 127.%d.2.%d:%d backup;\n", $u, $b, 13000 + $b;
    }
    $bulk .= "    }\n\n";
}

$ENV{TEST_NGINX_STRICT_BULK_UPSTREAMS} = $bulk;

run_tests();

__DATA__

=== TEST 1: large upstream set and repeated add/remove preserve counts/order/weights
--- http_config
$TEST_NGINX_STRICT_BULK_UPSTREAMS
--- config
    location = /t {
        content_by_lua_block {
            local upstream = require "ngx.dynamic_upstream"

            local function stats(name, backup)
                local peers = backup and upstream.get_backup_peers(name)
                              or upstream.get_primary_peers(name)
                local total = 0
                for _, peer in ipairs(peers) do
                    total = total + peer.weight
                end
                return #peers, total, peers[1] and peers[1].name or "nil",
                       peers[#peers] and peers[#peers].name or "nil"
            end

            local bulk_count = 0
            for _, name in ipairs(upstream.get_upstreams()) do
                if name:match("^bulk%d+$") then
                    bulk_count = bulk_count + 1
                end
            end

            local initial_ok = true
            for i = 1, 20 do
                local pc, psum = stats("bulk" .. i, false)
                local bc, bsum = stats("bulk" .. i, true)
                if pc ~= 20 or psum ~= 20 or bc ~= 5 or bsum ~= 5 then
                    initial_ok = false
                    break
                end
            end

            for i = 1, 50 do
                local addr = string.format("127.77.1.%d:%d", i, 15000 + i)
                local weight = (i % 5) + 1
                assert(upstream.add_server("bulk7", addr, weight, 1, 10, false))
                assert(upstream.add_peer("bulk7", addr))
            end

            local add_count, add_sum, add_first, add_last = stats("bulk7", false)

            for i = 1, 50 do
                local addr = string.format("127.77.1.%d:%d", i, 15000 + i)
                assert(upstream.remove_peer("bulk7", addr))
                assert(upstream.remove_server("bulk7", addr))
            end

            local final_count, final_sum, final_first, final_last = stats("bulk7", false)

            ngx.say("bulk_upstreams=", bulk_count)
            ngx.say("initial_ok=", initial_ok)
            ngx.say("after_add=", add_count, " sum=", add_sum,
                    " first=", add_first, " last=", add_last)
            ngx.say("after_remove=", final_count, " sum=", final_sum,
                    " first=", final_first, " last=", final_last)
        }
    }
--- request
GET /t
--- response_body
bulk_upstreams=20
initial_ok=true
after_add=70 sum=170 first=127.7.1.1:12001 last=127.77.1.50:15050
after_remove=20 sum=20 first=127.7.1.1:12001 last=127.7.1.20:12020
--- no_error_log
[error]



=== TEST 2: proxy_pass traffic changes after add_peer/remove_peer
--- http_config
    upstream live_traffic {
        server 127.0.0.1:19801;
    }

    server {
        listen 127.0.0.1:19801;
        location / {
            return 200 "old\n";
        }
    }

    server {
        listen 127.0.0.1:19802;
        location / {
            return 200 "new\n";
        }
    }
--- config
    location = /proxy {
        proxy_pass http://live_traffic;
    }

    location = /admin_add {
        content_by_lua_block {
            local upstream = require "ngx.dynamic_upstream"
            local ok, err = upstream.add_server("live_traffic", "127.0.0.1:19802", 1, 1, 10, false)
            if not ok then
                ngx.say("add_server err=", err)
                return
            end
            ok, err = upstream.add_peer("live_traffic", "127.0.0.1:19802")
            ngx.say("add_peer=", tostring(ok), " err=", tostring(err))
        }
    }

    location = /admin_remove {
        content_by_lua_block {
            local upstream = require "ngx.dynamic_upstream"
            local ok, err = upstream.remove_peer("live_traffic", "127.0.0.1:19801")
            ngx.say("remove_peer=", tostring(ok), " err=", tostring(err))
            ok, err = upstream.remove_server("live_traffic", "127.0.0.1:19801")
            ngx.say("remove_server=", tostring(ok), " err=", tostring(err))
        }
    }

    location = /t {
        content_by_lua_block {
            local before = ngx.location.capture("/proxy").body:gsub("%s+$", "")
            local add = ngx.location.capture("/admin_add")
            local remove = ngx.location.capture("/admin_remove")
            local after = ngx.location.capture("/proxy").body:gsub("%s+$", "")

            ngx.say("before=", before)
            ngx.say("add_status=", add.status)
            ngx.say("remove_status=", remove.status)
            ngx.say("after=", after)
        }
    }
--- request
GET /t
--- response_body
before=old
add_status=200
remove_status=200
after=new
--- no_error_log
[error]



=== TEST 3: workers(2) direct dynamic update is visible in the handling worker
--- http_config
    upstream worker_dyn {
        server 127.0.0.1:19901;
        server 127.0.0.1:19902;
    }
--- config
    location = /t {
        content_by_lua_block {
            local upstream = require "ngx.dynamic_upstream"
            local wid = ngx.worker.id()

            local ok, err = upstream.add_server("worker_dyn", "127.0.0.1:19903", 3, 1, 10, false)
            ngx.say("worker_id_valid=", tostring(wid == 0 or wid == 1))
            ngx.say("add_server=", tostring(ok), " err=", tostring(err))

            ok, err = upstream.add_peer("worker_dyn", "127.0.0.1:19903")
            ngx.say("add_peer=", tostring(ok), " err=", tostring(err))

            local peers = upstream.get_primary_peers("worker_dyn")
            ngx.say("count=", #peers)
            ngx.say("last=", peers[#peers].name, " weight=", peers[#peers].weight)
        }
    }
--- request
GET /t
--- response_body
worker_id_valid=true
add_server=true err=nil
add_peer=true err=nil
count=3
last=127.0.0.1:19903 weight=3
--- no_error_log
[error]



=== TEST 4: init_worker timer can add and remove dynamic server/peer
--- http_config
    lua_shared_dict timer_results 1m;

    upstream timer_dyn {
        server 127.0.0.1:20501;
    }

    init_worker_by_lua_block {
        ngx.timer.at(0, function(premature)
            if premature then
                return
            end

            local upstream = require "ngx.dynamic_upstream"
            local wid = ngx.worker.id()
            local addr = "127.0.0.1:" .. (20502 + wid)
            local result = {}

            local function put(label, value, err)
                result[#result + 1] = label .. "=" .. tostring(value)
                if err ~= nil then
                    result[#result + 1] = label .. "_err=" .. tostring(err)
                end
            end

            local ok, err = upstream.add_server("timer_dyn", addr, 2, 1, 10, false)
            put("add_server", ok, err)

            if ok then
                ok, err = upstream.add_peer("timer_dyn", addr)
                put("add_peer", ok, err)
            end

            local peers = upstream.get_primary_peers("timer_dyn")
            local servers = upstream.get_servers("timer_dyn")
            put("peers_after_add", peers and #peers or nil)
            put("servers_after_add", servers and #servers or nil)

            ok, err = upstream.remove_peer("timer_dyn", addr)
            put("remove_peer", ok, err)

            ok, err = upstream.remove_server("timer_dyn", addr)
            put("remove_server", ok, err)

            peers = upstream.get_primary_peers("timer_dyn")
            servers = upstream.get_servers("timer_dyn")
            put("peers_final", peers and #peers or nil)
            put("servers_final", servers and #servers or nil)

            ngx.shared.timer_results:set("worker:" .. wid,
                                         table.concat(result, " "))
        end)
    }
--- config
    location = /t {
        content_by_lua_block {
            local dict = ngx.shared.timer_results
            local wid = ngx.worker.id()
            local key = "worker:" .. wid
            local result

            for _ = 1, 50 do
                result = dict:get(key)
                if result then
                    break
                end
                ngx.sleep(0.02)
            end

            ngx.say("worker_id_valid=", tostring(wid == 0 or wid == 1))
            ngx.say("timer_result=", result or "missing")
        }
    }
--- request
GET /t
--- response_body
worker_id_valid=true
timer_result=add_server=true add_peer=true peers_after_add=2 servers_after_add=2 remove_peer=true remove_server=true peers_final=1 servers_final=1
--- no_error_log
[error]



=== TEST 5: backup peer set_peer_* and remove_peer paths
--- http_config
    upstream backup_edit {
        server 127.0.0.1:20001;
        server 127.0.0.1:20002 backup;
        server 127.0.0.1:20003 backup;
    }
--- config
    location = /t {
        content_by_lua_block {
            local upstream = require "ngx.dynamic_upstream"

            local ret, err = upstream.set_peer_weight("backup_edit", true, 1, 9)
            ngx.say("weight=", tostring(ret), " err=", tostring(err))
            ret, err = upstream.set_peer_max_fails("backup_edit", true, 0, 8)
            ngx.say("max_fails=", tostring(ret), " err=", tostring(err))
            ret, err = upstream.set_peer_fail_timeout("backup_edit", true, 1, 33)
            ngx.say("fail_timeout=", tostring(ret), " err=", tostring(err))

            local ok
            ok, err = upstream.remove_peer("backup_edit", "127.0.0.1:20002")
            ngx.say("remove_first_backup=", tostring(ok), " err=", tostring(err))

            local peers = upstream.get_backup_peers("backup_edit")
            ngx.say("backup_count=", #peers)
            ngx.say("remaining=", peers[1].name, " weight=", peers[1].weight,
                    " max_fails=", peers[1].max_fails,
                    " fail_timeout=", peers[1].fail_timeout)

            ok, err = upstream.remove_peer("backup_edit", "127.0.0.1:20003")
            ngx.say("remove_last_backup=", tostring(ok), " err=", tostring(err))
        }
    }
--- request
GET /t
--- response_body
weight=9 err=nil
max_fails=8 err=nil
fail_timeout=33 err=nil
remove_first_backup=true err=nil
backup_count=1
remaining=127.0.0.1:20003 weight=9 max_fails=1 fail_timeout=33
remove_last_backup=nil err=last peer cannot be removed
--- no_error_log
[error]



=== TEST 6: least_conn ip_hash and consistent hash dynamic add/remove
--- http_config
    upstream alg_lc {
        least_conn;
        server 127.0.0.1:20101;
        server 127.0.0.1:20102;
    }

    upstream alg_ip {
        ip_hash;
        server 127.0.0.1:20201;
        server 127.0.0.1:20202;
    }

    upstream alg_hash {
        hash $uri consistent;
        server 127.0.0.1:20301;
        server 127.0.0.1:20302;
    }
--- config
    location = /t {
        content_by_lua_block {
            local upstream = require "ngx.dynamic_upstream"

            local function churn(name, addr)
                local ok, err = upstream.add_server(name, addr, 2, 1, 10, false)
                if not ok then
                    ngx.say(name, " add_server=", tostring(ok), " err=", err)
                    return
                end

                ok, err = upstream.add_peer(name, addr)
                if not ok then
                    ngx.say(name, " add_peer=", tostring(ok), " err=", err)
                    return
                end

                local added = upstream.get_primary_peers(name)

                ok, err = upstream.remove_peer(name, addr)
                if not ok then
                    ngx.say(name, " remove_peer=", tostring(ok), " err=", err)
                    return
                end

                ok, err = upstream.remove_server(name, addr)
                if not ok then
                    ngx.say(name, " remove_server=", tostring(ok), " err=", err)
                    return
                end

                local final = upstream.get_primary_peers(name)
                ngx.say(name, " added=", #added, " final=", #final)
            end

            churn("alg_lc", "127.0.0.1:20103")
            churn("alg_ip", "127.0.0.1:20203")
            churn("alg_hash", "127.0.0.1:20303")
        }
    }
--- request
GET /t
--- response_body
alg_lc added=3 final=2
alg_ip added=3 final=2
alg_hash added=3 final=2
--- no_error_log
[error]



=== TEST 7: API arity and not-found error matrix
--- http_config
    upstream err_base {
        server 127.0.0.1:20401;
        server 127.0.0.1:20402;
    }
--- config
    location = /t {
        content_by_lua_block {
            local upstream = require "ngx.dynamic_upstream"

            local function contains(s, want)
                return s ~= nil and s:find(want, 1, true) ~= nil
            end

            local function throws(label, fn, want)
                local ok, err = pcall(fn)
                ngx.say(label, "=", tostring(not ok and contains(err, want)))
            end

            local function nilerr(label, fn, want)
                local ret, err = fn()
                ngx.say(label, "=", tostring(ret == nil and contains(err, want)))
            end

            throws("get_upstreams_arity", function() upstream.get_upstreams("x") end,
                   "no argument expected")
            throws("get_servers_arity", function() upstream.get_servers() end,
                   "exactly one argument expected")
            throws("get_primary_arity", function() upstream.get_primary_peers() end,
                   "exactly one argument expected")
            throws("get_backup_arity", function() upstream.get_backup_peers() end,
                   "exactly one argument expected")
            throws("set_down_arity", function() upstream.set_peer_down("err_base") end,
                   "exactly 4 arguments expected")
            throws("set_weight_arity", function() upstream.set_peer_weight("err_base") end,
                   "exactly 4 arguments expected")
            throws("set_max_fails_arity", function() upstream.set_peer_max_fails("err_base") end,
                   "exactly 4 arguments expected")
            throws("set_fail_timeout_arity", function() upstream.set_peer_fail_timeout("err_base") end,
                   "exactly 4 arguments expected")
            throws("add_server_arity", function() upstream.add_server("err_base") end,
                   "6 or 7 arguments expected")

            nilerr("get_servers_missing", function() return upstream.get_servers("missing") end,
                   "upstream not found")
            nilerr("get_primary_missing", function() return upstream.get_primary_peers("missing") end,
                   "upstream not found")
            nilerr("get_backup_missing", function() return upstream.get_backup_peers("missing") end,
                   "upstream not found")
            nilerr("set_down_missing", function() return upstream.set_peer_down("missing", false, 0, true) end,
                   "upstream not found")
            nilerr("set_weight_bad_id", function() return upstream.set_peer_weight("err_base", false, 99, 2) end,
                   "bad peer id")
            nilerr("set_backup_absent", function() return upstream.set_peer_down("err_base", true, 0, true) end,
                   "no backup peers")
            nilerr("add_server_missing", function()
                return upstream.add_server("missing", "127.0.0.1:20403", 1, 1, 10, false)
            end, "upstream \"missing\" not found")
            nilerr("add_server_bad_url", function()
                return upstream.add_server("err_base", "127.0.0.1:bad", 1, 1, 10, false)
            end, "URL parse error")
            nilerr("add_peer_missing", function() return upstream.add_peer("missing", "127.0.0.1:20403") end,
                   "upstream not found")
            nilerr("remove_server_missing", function() return upstream.remove_server("missing", "127.0.0.1:20401") end,
                   "upstream not found")
            nilerr("remove_server_absent", function() return upstream.remove_server("err_base", "127.0.0.1:20499") end,
                   "server not found")
            nilerr("remove_peer_missing", function() return upstream.remove_peer("missing", "127.0.0.1:20401") end,
                   "upstream not found")
            nilerr("remove_peer_absent", function() return upstream.remove_peer("err_base", "127.0.0.1:20499") end,
                   "peer not found")
        }
    }
--- request
GET /t
--- response_body
get_upstreams_arity=true
get_servers_arity=true
get_primary_arity=true
get_backup_arity=true
set_down_arity=true
set_weight_arity=true
set_max_fails_arity=true
set_fail_timeout_arity=true
add_server_arity=true
get_servers_missing=true
get_primary_missing=true
get_backup_missing=true
set_down_missing=true
set_weight_bad_id=true
set_backup_absent=true
add_server_missing=true
add_server_bad_url=true
add_peer_missing=true
remove_server_missing=true
remove_server_absent=true
remove_peer_missing=true
remove_peer_absent=true
--- no_error_log
[error]
