Name
====

ngx_lua_upstream - dynamic OpenResty upstream mutation API for `ngx.dynamic_upstream`

Table of Contents
=================

* [Name](#name)
* [Status](#status)
* [Production Model](#production-model)
* [Synopsis](#synopsis)
* [Functions](#functions)
    * [get_upstreams](#get_upstreams)
    * [get_servers](#get_servers)
    * [get_primary_peers](#get_primary_peers)
    * [get_backup_peers](#get_backup_peers)
    * [set_peer_down](#set_peer_down)
    * [set_peer_weight](#set_peer_weight)
    * [set_peer_max_fails](#set_peer_max_fails)
    * [set_peer_max_conns](#set_peer_max_conns)
    * [set_peer_fail_timeout](#set_peer_fail_timeout)
    * [current_upstream_name](#current_upstream_name)
    * [add_server](#add_server)
    * [add_peer](#add_peer)
    * [remove_server](#remove_server)
    * [remove_peer](#remove_peer)
* [Compatibility](#compatibility)
* [Installation](#installation)
* [Credits](#credits)
* [Copyright and License](#copyright-and-license)
* [See Also](#see-also)

Status
======

This module is maintained for high-performance, non-zone OpenResty upstream
management. It is designed for environments that prefer request-path
performance over immediate cross-worker consistency.

This fork registers the Lua module as `ngx.dynamic_upstream` (not
`ngx.upstream`) so that it can coexist with the upstream
[`lua-upstream-nginx-module`](https://github.com/openresty/lua-upstream-nginx-module)
in the same Nginx/OpenResty build. Configure both with their own
`--add-module=` paths; call the read-only official API via
`require "ngx.upstream"` and the mutation API (`add_server`, `add_peer`,
`remove_server`, `remove_peer`, `set_peer_weight`, ...) via
`require "ngx.dynamic_upstream"`.

Production Model
================

This module intentionally does **not** support Nginx upstream shared-memory
`zone`. Do not configure `zone` in upstream blocks managed by this module.
All mutation APIs (`set_peer_*`, `add_server`, `remove_server`, `add_peer`, and
`remove_peer`) return `upstream zone is not supported` when a shared-memory
upstream is detected.

The expected production model is:

* Use normal non-zone upstreams only.
* Treat each worker's upstream peer data as a local runtime copy.
* Synchronize changes across workers outside this module, for example by using
  `ngx.shared.DICT`, timers, or an internal control-plane log.
* Accept short propagation delay between workers; the requirement is eventual
  consistency, not immediate global consistency.
* Prefer low overhead on the request path. Runtime fields such as `conns` may
  be temporarily conservative after peer replacement; this is acceptable when
  performance has priority over exact instantaneous counters.

This module is not intended to be used as a generic replacement for Nginx
upstream `zone` or Nginx Plus-style shared upstream management.

Synopsis
========

```nginx
http {
    upstream foo.com {
        server 127.0.0.1 fail_timeout=53 weight=4 max_fails=100;
        server 127.0.0.5:81;
    }

    upstream bar {
        server 127.0.0.2;
    }

    server {
        listen 8080;

        # sample output for the following /upstream interface:
        # upstream foo.com:
        #     addr = 127.0.0.1:80, weight = 4, fail_timeout = 53, max_fails = 100
        #     addr = 127.0.0.5:81, weight = 1, fail_timeout = 10, max_fails = 1
        # upstream bar:
        #     addr = 127.0.0.2:80, weight = 1, fail_timeout = 10, max_fails = 1

        location = /upstreams {
            default_type text/plain;
            content_by_lua '
                local concat = table.concat
                local fields = { "addr", "weight", "fail_timeout", "max_fails" }
                local upstream = require "ngx.dynamic_upstream"
                local get_servers = upstream.get_servers
                local get_upstreams = upstream.get_upstreams

                local us = get_upstreams()
                for _, u in ipairs(us) do
                    ngx.say("upstream ", u, ":")
                    local srvs, err = get_servers(u)
                    if not srvs then
                        ngx.say("failed to get servers in upstream ", u)
                    else
                        for _, srv in ipairs(srvs) do
                            local first = true
                            for _, k in ipairs(fields) do
                                local v = srv[k]
                                if v ~= nil then
                                    if first then
                                        first = false
                                        ngx.print("    ")
                                    else
                                        ngx.print(", ")
                                    end
                                    if type(v) == "table" then
                                        ngx.print(k, " = {", concat(v, ", "), "}")
                                    else
                                        ngx.print(k, " = ", v)
                                    end
                                end
                            end
                            ngx.print("\\n")
                        end
                    end
                end
            ';
        }
    }
}
```

Functions
=========

[Back to TOC](#table-of-contents)

get_upstreams
-------------
`syntax: names = upstream.get_upstreams()`

Get a list of the names for all the named upstream groups (i.e., explicit `upstream {}` blocks).

Note that implicit upstream groups created by `proxy_pass` and etc are excluded.

[Back to TOC](#table-of-contents)

get_servers
-----------
`syntax: servers = upstream.get_servers(upstream_name)`

Get configurations for all the servers in the specified upstream group. Please one server may take multiple addresses when its server name can be resolved to multiple addresses.

The return value is an array-like Lua table. Each table entry is a hash-like Lua table that takes the following keys:

* addr

    socket address(es). can be either a Lua string or an array-like Lua table of Lua strings.
* name
* backup
* fail_timeout
* max_conns
* max_fails
* weight

[Back to TOC](#table-of-contents)

get_primary_peers
---------
`syntax: peers = upstream.get_primary_peers(upstream_name)`

Get configurations for all the primary (non-backup) peers in the specified upstream group.

The return value is an array-like Lua table for all the primary peers. Each table entry is a (nested) hash-like Lua table that takes the following keys:

* current_weight
* effective_weight
* fail_timeout
* fails
* id

    Identifier (ID) for the peer. This ID can be used to reference a peer in a group in the peer modifying API.
* max_fails
* max_conns
* conns
* name

    Socket address for the current peer
* weight
* accessed

    Timestamp for the last access (in seconds since the Epoch)
* checked

    Timestamp for the last check (in seconds since the Epoch)

[Back to TOC](#table-of-contents)

get_backup_peers
----------------
`syntax: peers = upstream.get_backup_peers(upstream_name)`

Get configurations for all the backup peers in the specified upstream group.

The return value has the same structure as [get_primary_peers](#get_primary_peers) function.

[Back to TOC](#table-of-contents)

set_peer_down
-------------
`syntax: ok, err = upstream.set_peer_down(upstream_name, is_backup, peer_id, down_value)`

Set the "down" (boolean) attribute of the specified peer.

To uniquely specify a peer, you need to specify the upstream name, whether or not it is a backup peer, and the peer id (starting from 0).

Note that this method only changes the peer settings in the current Nginx worker
process. You need to synchronize the changes across all the Nginx workers yourself if you
want a server-wide change (for example, by means of [ngx_lua](https://github.com/openresty/lua-nginx-module#ngxshareddict)'s [ngx.shared.DICT](https://github.com/openresty/lua-nginx-module#ngxshareddict)).

Below is an example. Consider we have a "bar" upstream block in `nginx.conf`:

```nginx
upstream bar {
    server 127.0.0.2;
    server 127.0.0.3 backup;
    server 127.0.0.4 fail_timeout=23 weight=7 max_fails=200 backup;
}
```

then

```lua
upstream.set_peer_down("bar", false, 0, true)
```

will turn down the primary peer corresponding to `server 127.0.0.2`.

Similarly,

```lua
upstream.set_peer_down("bar", true, 1, true)
```

will turn down the backup peer corresponding to `server 127.0.0.4 ...`.

You can turn on a peer again by providing a `false` value as the 4th argument.

[Back to TOC](#table-of-contents)

set_peer_weight
---------------
`syntax: weight, err = upstream.set_peer_weight(upstream_name, is_backup, peer_id, weight)`

Set the runtime peer weight. `weight` must be greater than 0. The call updates
the current worker only and returns the new weight on success.

[Back to TOC](#table-of-contents)

set_peer_max_fails
------------------
`syntax: max_fails, err = upstream.set_peer_max_fails(upstream_name, is_backup, peer_id, max_fails)`

Set the runtime `max_fails` value. `max_fails` must be greater than or equal to
0. A value of 0 follows Nginx semantics and disables failure accounting for the
peer.

[Back to TOC](#table-of-contents)

set_peer_max_conns
------------------
`syntax: max_conns, err = upstream.set_peer_max_conns(upstream_name, is_backup, peer_id, max_conns)`

Set the runtime `max_conns` value for a peer. `max_conns` must be greater than
or equal to 0. A value of 0 follows Nginx semantics and disables the
simultaneous-connection limit for the peer (Nginx skips the `conns >= max_conns`
check when `max_conns` is 0).

The call updates the current worker only and returns the new value on success.

Note: for non-zone upstreams (the supported mode of this module), `max_conns` is
counted per-worker, not globally.

[Back to TOC](#table-of-contents)

set_peer_fail_timeout
---------------------
`syntax: fail_timeout, err = upstream.set_peer_fail_timeout(upstream_name, is_backup, peer_id, fail_timeout)`

Set the runtime `fail_timeout` value in seconds. `fail_timeout` must be greater
than 0.

[Back to TOC](#table-of-contents)

current_upstream_name
---------------------
`syntax: name = upstream.current_upstream_name()`

Return the upstream name for the current proxied request, including the port
when the upstream block was declared with one. It returns `nil` when the current
request is not attached to an upstream.

[Back to TOC](#table-of-contents)

add_server
----------
`syntax: ok, err = upstream.add_server(upstream_name, address, weight, max_fails, fail_timeout, is_backup[, max_conns])`

Add a server entry to the upstream server configuration layer
(`uscf->servers`) in the current Nginx worker. This does not create a runtime
peer by itself; call `add_peer` afterwards when the new address should start
receiving traffic.

If the server already exists, the call returns `nil` and an error. `weight` and
`fail_timeout` must be greater than 0. `max_fails` may be 0. The server address
must resolve to exactly one address; dynamic expansion of one server into
multiple runtime peers is not supported by this API.

The optional 7th argument `max_conns` sets the per-worker simultaneous-connection
limit for peers later materialised from this server (via `add_peer`). It must be
greater than or equal to 0; a value of 0 disables the limit (Nginx semantics).
When the argument is omitted, `max_conns` defaults to 0, preserving backward
compatibility with existing 6-argument callers.

Runtime changes are worker-local. Synchronize the same operation across workers
outside this module when a server-wide change is required.
This API rejects upstreams configured with shared-memory `zone`.

[Back to TOC](#table-of-contents)

add_peer
--------
`syntax: ok, err = upstream.add_peer(upstream_name, address)`

Add a server from the configuration layer to the runtime back-end peer list in
the current Nginx worker. The server must already exist in `uscf->servers`,
usually via `add_server`. If the peer already exists, the call returns `nil`
and an error.

This API is suitable for non-zone upstreams only. It returns
`upstream zone is not supported` when the upstream uses shared-memory `zone`.
It returns `upstream random is not supported` when the upstream uses the
`random` load-balancing method. For `hash ... consistent`, the module rebuilds
the Nginx consistent-hash ring after runtime peer changes.

Runtime changes are worker-local. Delayed cross-worker propagation is
acceptable; this module targets eventual worker consistency with minimal
request-path overhead.

[Back to TOC](#table-of-contents)

remove_server
-----------
`syntax: ok, err = upstream.remove_server(upstream_name, address)`

Remove a server entry from the upstream server configuration layer
(`uscf->servers`) in the current Nginx worker. This does not remove an existing
runtime peer by itself; call `remove_peer` first when traffic should stop before
the configuration entry is removed.

If the server does not exist, the call returns `nil` and an error. Runtime
changes are worker-local. Synchronize the same operation across workers outside
this module when a server-wide change is required.
This API rejects upstreams configured with shared-memory `zone`.

[Back to TOC](#table-of-contents)

remove_peer
-----------
```
syntax: ok, err = upstream.remove_peer(upstream_name, address)
syntax: ok, err = upstream.remove_peer(upstream_name, is_backup, peer_id)
```

Remove a server from the runtime back-end peer list in the current Nginx
worker. This does not remove the corresponding configuration-layer server
entry; call `remove_server` afterwards when the configuration entry should also
be deleted.

Two addressing modes are supported:

* **By address (2 arguments)** — match the peer whose `name` equals `address`
  (e.g. `"127.0.0.1:8080"`). Scans both primary and backup chains.
* **By id (3 arguments)** — match the peer at index `peer_id` (0-based) in the
  primary chain (when `is_backup` is `false`) or the backup chain (when
  `is_backup` is `true`). Mirrors the signature of the `set_peer_*` family and
  lets you remove a peer returned by `get_primary_peers` / `get_backup_peers`
  directly by its `id` field without re-parsing its address.

If the peer does not exist, the call returns `nil` and an error. This method
refuses to remove the last peer in a primary or backup peer list.

This API is suitable for non-zone upstreams only. It returns
`upstream zone is not supported` when the upstream uses shared-memory `zone`.
It returns `upstream random is not supported` when the upstream uses the
`random` load-balancing method. For `hash ... consistent`, the module rebuilds
the Nginx consistent-hash ring after runtime peer changes.

[Back to TOC](#table-of-contents)

Compatibility
=============

This fork is validated against the bundled OpenResty/Nginx source tree in this
workspace, especially OpenResty `1.29.2.3` with Nginx `1.29.2`. The supported
runtime mode is non-zone upstream only.

Unsupported:

* upstream blocks with `zone`;
* runtime add/remove of peers in upstream blocks using the `random`
  load-balancing method;
* one server name resolving to multiple runtime peers in mutation APIs;
* immediate cross-worker consistency without an external synchronization layer;
* exact global runtime counters across workers.

Other OpenResty/Nginx versions may work only when their upstream round-robin
structures and balancing hooks remain compatible. Verify them with the
Test::Nginx suite before using this module in production.

[Back to TOC](#table-of-contents)

Installation
============

This fork is not the bundled read-only OpenResty upstream module. Build it
explicitly with `--add-module=../ngx_lua_upstream` and load the mutation API
with `require "ngx.dynamic_upstream"`.

In this workspace, prefer the local arm64 rebuild service:

```bash
curl http://127.0.0.1:9991/status
curl http://127.0.0.1:9991/reinstall
```

For manual rebuilds, run from the sibling OpenResty source tree and keep this
fork as the module path:

```bash
cd /Users/selboo/Selboo/github/dynamic-upstream/openresty-1.29.2.3
./configure ... --add-module=../ngx_lua_upstream
make -j 8
make install
```

If you need a full local configure line, use the command recorded in
`TODO-CODEX.md` / `TODO-CLAUDE.md` and keep
`--add-module=../ngx_lua_upstream`. Do not edit the official bundled copy under
`../openresty-1.29.2.3/bundle/ngx_lua_upstream-0.07/` for this fork's logic.

[Back to TOC](#table-of-contents)

Credits
=======

Original module author: Yichun "agentzh" Zhang (章亦春) <agentzh@gmail.com>,
CloudFlare Inc.

This fork registers the mutation API as `ngx.dynamic_upstream` and maintains
non-zone dynamic upstream management behavior separately from the official
read-only `ngx.upstream` module.

[Back to TOC](#table-of-contents)

Copyright and License
=====================

This module is licensed under the BSD license.

Copyright (C) 2014-2015, by Yichun "agentzh" Zhang, CloudFlare Inc.

All rights reserved.

Redistribution and use in source and binary forms, with or without modification, are permitted provided that the following conditions are met:

* Redistributions of source code must retain the above copyright notice, this list of conditions and the following disclaimer.

* Redistributions in binary form must reproduce the above copyright notice, this list of conditions and the following disclaimer in the documentation and/or other materials provided with the distribution.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

[Back to TOC](#table-of-contents)

See Also
========
* the ngx_lua module: http://github.com/openresty/lua-nginx-module#readme
* the official read-only upstream API:
  https://github.com/openresty/lua-upstream-nginx-module

[Back to TOC](#table-of-contents)
