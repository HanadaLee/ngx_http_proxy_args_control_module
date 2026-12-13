
/*
 * Copyright (C) Hanada
 */


#include <ngx_config.h>
#include <ngx_core.h>
#include <ngx_http.h>

#if !defined(NGX_HTTP_PROXY_FILTER) || !(NGX_HTTP_PROXY_FILTER)
#error "ngx_http_proxy_args_control_module requires NGX_HTTP_PROXY_FILTER"
#endif

#include <ngx_http_proxy_filter_module.h>

#if (NGX_EXPR)
#include <ngx_http_expr_module.h>
#endif


typedef enum {
    NGX_HTTP_PROXY_ARGS_CONTROL_SET = 0,
    NGX_HTTP_PROXY_ARGS_CONTROL_ADD,
    NGX_HTTP_PROXY_ARGS_CONTROL_APPEND,
    NGX_HTTP_PROXY_ARGS_CONTROL_REWRITE,
    NGX_HTTP_PROXY_ARGS_CONTROL_CLEAR,
    NGX_HTTP_PROXY_ARGS_CONTROL_CLEAR_ALL,
    NGX_HTTP_PROXY_ARGS_CONTROL_KEEP,
    NGX_HTTP_PROXY_ARGS_CONTROL_PASS
} ngx_http_proxy_args_control_opcode_e;


typedef struct {
    ngx_uint_t                 opcode;
    ngx_str_t                  name;
    ngx_array_t               *name_list;
    ngx_http_complex_value_t  *value;
#if (NGX_EXPR)
    ngx_expr_when_id_t         expr_id;
#else
    ngx_http_complex_value_t  *filter;
    ngx_flag_t                 negative;
#endif
    ngx_flag_t                 ignore_case;
    ngx_flag_t                 next;
    ngx_flag_t                 break_flag;
    ngx_flag_t                 wildcard;
    ngx_uint_t                 slot;
    ngx_uint_t                 folded;
    ngx_uint_t                 insensitive;
} ngx_http_proxy_args_control_rule_t;


typedef struct {
    ngx_array_t               *rules;
    ngx_uint_t                 rules_cnt;
} ngx_http_proxy_args_control_loc_conf_t;


typedef struct {
    ngx_str_t                  name;
    ngx_str_t                  value;
    ngx_uint_t                 has_equal;
    ngx_uint_t                 cleared;
} ngx_http_proxy_args_control_arg_t;


typedef struct {
    ngx_uint_t                *bits;
    ngx_uint_t                 size;
    ngx_uint_t                 word;
} ngx_http_proxy_args_control_bitmap_t;


static ngx_int_t ngx_http_proxy_args_control_filter(ngx_http_request_t *r,
    ngx_http_proxy_filter_ctx_t *ctx);
static ngx_int_t ngx_http_proxy_args_control_init(ngx_conf_t *cf);

static ngx_int_t ngx_http_proxy_args_control_parse_arg_value(
    ngx_http_request_t *r, ngx_str_t *src, ngx_array_t *args);

static ngx_int_t ngx_http_proxy_args_control_exec(ngx_http_request_t *r,
    ngx_http_proxy_filter_ctx_t *ctx, ngx_array_t *rules, ngx_uint_t rules_cnt);
static ngx_array_t *ngx_http_proxy_args_control_parse_uri_args(
    ngx_http_request_t *r, ngx_str_t *uri, ngx_str_t *path);
static ngx_int_t ngx_http_proxy_args_control_match_condition(
    ngx_http_request_t *r, ngx_http_proxy_args_control_rule_t *rule);
static ngx_int_t ngx_http_proxy_args_control_exec_rule(ngx_http_request_t *r,
    ngx_array_t *arguments, ngx_http_proxy_args_control_rule_t *rule,
    ngx_uint_t *changed);
static ngx_int_t ngx_http_proxy_args_control_rebuild_uri(ngx_http_request_t *r,
    ngx_str_t *path, ngx_array_t *args, ngx_str_t *uri);
static ngx_int_t ngx_http_proxy_args_control_match_rule_name(ngx_str_t *name,
    ngx_http_proxy_args_control_rule_t *rule);
static ngx_int_t ngx_http_proxy_args_control_match_name(ngx_str_t *name,
    ngx_str_t *pattern, ngx_flag_t ignore_case);

static char *ngx_http_proxy_args_control_directive(ngx_conf_t *cf,
    ngx_command_t *cmd, void *conf);

static void *ngx_http_proxy_args_control_create_loc_conf(ngx_conf_t *cf);
static char *ngx_http_proxy_args_control_merge_loc_conf(ngx_conf_t *cf,
    void *parent, void *child);

static void ngx_http_proxy_args_control_index(
    ngx_http_proxy_args_control_loc_conf_t *conf,
    ngx_http_proxy_args_control_rule_t *rule);
static ngx_int_t ngx_http_proxy_args_control_bitmap_init(
    ngx_http_proxy_args_control_bitmap_t *bm, ngx_uint_t size,
    ngx_pool_t *pool);
static void ngx_http_proxy_args_control_bitmap_set(
    ngx_http_proxy_args_control_bitmap_t *bm, ngx_uint_t bit);
static ngx_int_t ngx_http_proxy_args_control_bitmap_isset(
    ngx_http_proxy_args_control_bitmap_t *bm, ngx_uint_t bit);


static ngx_command_t  ngx_http_proxy_args_control_commands[] = {

    { ngx_string("proxy_arg_control"),
      NGX_HTTP_MAIN_CONF|NGX_HTTP_SRV_CONF|NGX_HTTP_LOC_CONF|NGX_HTTP_LIF_CONF
#if (NGX_EXPR)
                        |NGX_HTTP_MAIN_WHEN_CONF|NGX_HTTP_SRV_WHEN_CONF
                        |NGX_HTTP_LOC_WHEN_CONF
#endif
                        |NGX_CONF_2MORE,
      ngx_http_proxy_args_control_directive,
      NGX_HTTP_LOC_CONF_OFFSET,
      0,
      NULL },

      ngx_null_command
};


static ngx_http_module_t  ngx_http_proxy_args_control_module_ctx = {
    NULL,                                          /* preconfiguration */
    ngx_http_proxy_args_control_init,              /* postconfiguration */
    NULL,                                          /* create main conf */
    NULL,                                          /* init main conf */
    NULL,                                          /* create server conf */
    NULL,                                          /* merge server conf */
    ngx_http_proxy_args_control_create_loc_conf,   /* create loc conf */
    ngx_http_proxy_args_control_merge_loc_conf     /* merge loc conf */
};


ngx_module_t  ngx_http_proxy_args_control_module = {
    NGX_MODULE_V1,
    &ngx_http_proxy_args_control_module_ctx,        /* module context */
    ngx_http_proxy_args_control_commands,           /* directives */
    NGX_HTTP_MODULE,                                /* module type */
    NULL,                                           /* init master */
    NULL,                                           /* init module */
    NULL,                                           /* init process */
    NULL,                                           /* init thread */
    NULL,                                           /* exit thread */
    NULL,                                           /* exit process */
    NULL,                                           /* exit master */
    NGX_MODULE_V1_PADDING
};


static void
ngx_http_proxy_args_control_index(ngx_http_proxy_args_control_loc_conf_t *conf,
    ngx_http_proxy_args_control_rule_t *rule)
{
    ngx_http_proxy_args_control_rule_t  *r;

    rule->slot = NGX_CONF_UNSET_UINT;
    rule->folded = NGX_CONF_UNSET_UINT;
    rule->insensitive = NGX_CONF_UNSET_UINT;

    if (rule->wildcard || rule->opcode == NGX_HTTP_PROXY_ARGS_CONTROL_KEEP) {
        return;
    }

    for (r = conf->rules->elts; r < rule; r++) {
        if (r->wildcard
            || r->opcode == NGX_HTTP_PROXY_ARGS_CONTROL_KEEP
            || r->name.len != rule->name.len
            || ngx_strncasecmp(r->name.data, rule->name.data, r->name.len)
               != 0)
        {
            continue;
        }

        /* A case-insensitive rule conflicts with every spelling. */
        if (r->folded == NGX_CONF_UNSET_UINT) {
            r->folded = conf->rules_cnt++;
            r->insensitive = conf->rules_cnt++;
        }

        rule->folded = r->folded;
        rule->insensitive = r->insensitive;

        if (ngx_strncmp(r->name.data, rule->name.data, r->name.len) != 0) {
            continue;
        }

        if (r->slot == NGX_CONF_UNSET_UINT) {
            r->slot = conf->rules_cnt++;
        }

        rule->slot = r->slot;

        return;
    }
}


static ngx_int_t
ngx_http_proxy_args_control_bitmap_init(
    ngx_http_proxy_args_control_bitmap_t *bm, ngx_uint_t size, ngx_pool_t *pool)
{
    ngx_uint_t  n;

    bm->size = size;

    if (size <= NGX_PTR_SIZE * 8) {
        bm->word = 0;
        bm->bits = &bm->word;

        return NGX_OK;
    }

    n = (size - 1) / (NGX_PTR_SIZE * 8) + 1;

    bm->bits = ngx_pcalloc(pool, n * sizeof(ngx_uint_t));
    if (bm->bits == NULL) {
        return NGX_ERROR;
    }

    return NGX_OK;
}


static void
ngx_http_proxy_args_control_bitmap_set(ngx_http_proxy_args_control_bitmap_t *bm,
    ngx_uint_t bit)
{
    if (bit < bm->size) {
        bm->bits[bit / (NGX_PTR_SIZE * 8)]
            |= (ngx_uint_t) 1 << (bit % (NGX_PTR_SIZE * 8));
    }
}


static ngx_int_t
ngx_http_proxy_args_control_bitmap_isset(
    ngx_http_proxy_args_control_bitmap_t *bm, ngx_uint_t bit)
{
    if (bit >= bm->size) {
        return NGX_DECLINED;
    }

    if ((bm->bits[bit / (NGX_PTR_SIZE * 8)]
         & ((ngx_uint_t) 1 << (bit % (NGX_PTR_SIZE * 8))))
        == 0)
    {
        return NGX_DECLINED;
    }

    return NGX_OK;
}


static ngx_int_t
ngx_http_proxy_args_control_parse_arg_value(ngx_http_request_t *r,
    ngx_str_t *src, ngx_array_t *args)
{
    u_char                             *start, *end, *last, *eq;
    ngx_http_proxy_args_control_arg_t  *arg;

    if (src == NULL || src->len == 0) {
        return NGX_OK;
    }

    start = src->data;
    end = src->data + src->len;

    for ( ;; ) {

        last = ngx_strlchr(start, end, '&');
        if (last == NULL) {
            last = end;
        }

        arg = ngx_array_push(args);
        if (arg == NULL) {
            return NGX_ERROR;
        }

        eq = ngx_strlchr(start, last, '=');
        if (eq == NULL) {
            arg->name.data = start;
            arg->name.len = last - start;
            arg->value.data = last;
            arg->value.len = 0;
            arg->has_equal = 0;

        } else {
            arg->name.data = start;
            arg->name.len = eq - start;
            arg->value.data = eq + 1;
            arg->value.len = last - eq - 1;
            arg->has_equal = 1;
        }

        arg->cleared = 0;

        if (last == end) {
            break;
        }

        start = last + 1;
    }

    return NGX_OK;
}


static ngx_int_t
ngx_http_proxy_args_control_filter(ngx_http_request_t *r,
    ngx_http_proxy_filter_ctx_t *ctx)
{
    ngx_int_t                                rc;
    ngx_http_proxy_args_control_loc_conf_t  *clcf;

    clcf = ngx_http_get_module_loc_conf(r, ngx_http_proxy_args_control_module);

    rc = ngx_http_proxy_args_control_exec(r, ctx, clcf->rules, clcf->rules_cnt);
    if (rc != NGX_OK) {
        return rc;
    }

    return NGX_DECLINED;
}


static ngx_int_t
ngx_http_proxy_args_control_exec(ngx_http_request_t *r,
    ngx_http_proxy_filter_ctx_t *ctx, ngx_array_t *rules, ngx_uint_t rules_cnt)
{
    ngx_int_t                             rc;
    ngx_str_t                            *uri;
    ngx_str_t                             path, new_uri;
    ngx_uint_t                            i, bit;
    ngx_uint_t                            changed, filtered;
    ngx_array_t                          *args;
    ngx_http_proxy_args_control_rule_t   *rule;
    ngx_http_proxy_args_control_bitmap_t  locked;

    if (rules == NULL || rules->nelts == 0) {
        return NGX_DECLINED;
    }

    if (ngx_http_proxy_filter_get_uri(r, ctx, &uri) != NGX_OK) {
        return NGX_ERROR;
    }

    if (ngx_http_proxy_args_control_bitmap_init(&locked, rules_cnt, r->pool)
        != NGX_OK)
    {
        return NGX_ERROR;
    }

    ngx_str_null(&path);
    args = NULL;
    filtered = 0;
    rule = rules->elts;

    for (i = 0; i < rules->nelts; i++) {

        if (rule[i].folded != NGX_CONF_UNSET_UINT) {
            bit = rule[i].ignore_case ? rule[i].folded : rule[i].insensitive;

            if (ngx_http_proxy_args_control_bitmap_isset(&locked, bit) == NGX_OK
                || ngx_http_proxy_args_control_bitmap_isset(&locked,
                                                            rule[i].slot)
                   == NGX_OK)
            {
                continue;
            }
        }

        rc = ngx_http_proxy_args_control_match_condition(r, &rule[i]);
        if (rc == NGX_ERROR) {
            return rc;
        }

        if (rc == NGX_DECLINED) {
            continue;
        }

        if (rule[i].opcode != NGX_HTTP_PROXY_ARGS_CONTROL_PASS) {
            if (args == NULL) {
                args = ngx_http_proxy_args_control_parse_uri_args(r, uri,
                                                                  &path);
                if (args == NULL) {
                    return NGX_ERROR;
                }
            }

            rc = ngx_http_proxy_args_control_exec_rule(r, args, &rule[i],
                                                       &changed);
            if (rc != NGX_OK) {
                return rc;
            }

            if (changed) {
                filtered = 1;
            }
        }

        if (!rule[i].next && rule[i].folded != NGX_CONF_UNSET_UINT) {
            ngx_http_proxy_args_control_bitmap_set(&locked, rule[i].folded);

            bit = rule[i].ignore_case ? rule[i].insensitive : rule[i].slot;

            ngx_http_proxy_args_control_bitmap_set(&locked, bit);
        }

        if (rule[i].break_flag) {
            break;
        }
    }

    if (!filtered) {
        return NGX_DECLINED;
    }

    if (ngx_http_proxy_args_control_rebuild_uri(r, &path, args, &new_uri)
        != NGX_OK)
    {
        return NGX_ERROR;
    }

    return ngx_http_proxy_filter_set_uri(r, ctx, &new_uri);
}


static ngx_array_t *
ngx_http_proxy_args_control_parse_uri_args(ngx_http_request_t *r,
    ngx_str_t *uri, ngx_str_t *path)
{
    u_char       *p, *last;
    ngx_str_t     query;
    ngx_array_t  *args;

    args = ngx_array_create(r->pool, 4,
                            sizeof(ngx_http_proxy_args_control_arg_t));
    if (args == NULL) {
        return NULL;
    }

    last = uri->data + uri->len;
    p = ngx_strlchr(uri->data, last, '?');

    if (p == NULL) {
        *path = *uri;
        return args;
    }

    path->data = uri->data;
    path->len = p - uri->data;

    query.data = p + 1;
    query.len = last - query.data;

    if (ngx_http_proxy_args_control_parse_arg_value(r, &query, args)
        != NGX_OK)
    {
        return NULL;
    }

    return args;
}


static ngx_int_t
ngx_http_proxy_args_control_match_condition(ngx_http_request_t *r,
    ngx_http_proxy_args_control_rule_t *rule)
{
#if (NGX_EXPR)

    if (ngx_http_expr_get_result(r, rule->expr_id) != NGX_EXPR_WHEN_HIT) {
        return NGX_DECLINED;
    }

#else
    ngx_str_t  value;

    if (rule->filter == NULL) {
        return NGX_OK;
    }

    if (ngx_http_complex_value(r, rule->filter, &value) != NGX_OK) {
        return NGX_ERROR;
    }

    if (value.len == 0 || (value.len == 1 && value.data[0] == '0')) {
        if (!rule->negative) {
            return NGX_DECLINED;
        }

    } else if (rule->negative) {
        return NGX_DECLINED;
    }

#endif

    return NGX_OK;
}


static ngx_int_t
ngx_http_proxy_args_control_exec_rule(ngx_http_request_t *r,
    ngx_array_t *arguments, ngx_http_proxy_args_control_rule_t *rule,
    ngx_uint_t *changed)
{
    ngx_str_t                           value, *n;
    ngx_uint_t                          i, j, found, matched, kept;
    ngx_http_proxy_args_control_arg_t  *argument;

    *changed = 0;

    argument = arguments->elts;

    if (rule->opcode == NGX_HTTP_PROXY_ARGS_CONTROL_CLEAR_ALL) {
        for (i = 0; i < arguments->nelts; i++) {
            if (argument[i].cleared) {
                continue;
            }

            argument[i].cleared = 1;
            *changed = 1;
        }

        return NGX_OK;
    }

    if (rule->opcode == NGX_HTTP_PROXY_ARGS_CONTROL_KEEP) {
        kept = 0;

        for (i = 0; i < arguments->nelts; i++) {
            if (argument[i].cleared) {
                continue;
            }

            found = 0;

            for (j = 0; j < rule->name_list->nelts; j++) {
                n = (ngx_str_t *) rule->name_list->elts + j;

                if (ngx_http_proxy_args_control_match_name(&argument[i].name, n,
                                                           rule->ignore_case)
                    == NGX_OK)
                {
                    found = 1;
                    break;
                }
            }

            if (!found) {
                continue;
            }

            if (kept != i) {
                argument[kept] = argument[i];
            }

            kept++;
        }

        arguments->nelts = kept;
        *changed = 1;

        return NGX_OK;
    }

    if (rule->opcode != NGX_HTTP_PROXY_ARGS_CONTROL_CLEAR) {
        if (ngx_http_complex_value(r, rule->value, &value) != NGX_OK) {
            return NGX_ERROR;
        }
    }

    if (rule->opcode == NGX_HTTP_PROXY_ARGS_CONTROL_APPEND) {
        if (value.len == 0) {
            return NGX_OK;
        }

        argument = ngx_array_push(arguments);
        if (argument == NULL) {
            return NGX_ERROR;
        }

        argument->name = rule->name;
        argument->value = value;
        argument->has_equal = 1;
        argument->cleared = 0;
        *changed = 1;

        return NGX_OK;
    }

    found = 0;
    argument = arguments->elts;

    for (i = 0; i < arguments->nelts; i++) {
        if (argument[i].cleared) {
            continue;
        }

        if (ngx_http_proxy_args_control_match_rule_name(&argument[i].name, rule)
            != NGX_OK)
        {
            continue;
        }

        if (rule->opcode == NGX_HTTP_PROXY_ARGS_CONTROL_ADD) {
            found = 1;
            break;
        }

        matched = found;
        found = 1;

        if (rule->opcode == NGX_HTTP_PROXY_ARGS_CONTROL_CLEAR
            || value.len == 0
            || matched)
        {
            argument[i].cleared = 1;
            *changed = 1;
            continue;
        }

        argument[i].value = value;
        argument[i].has_equal = 1;
        *changed = 1;
    }

    if (found) {
        return NGX_OK;
    }

    if (rule->opcode == NGX_HTTP_PROXY_ARGS_CONTROL_CLEAR
        || rule->opcode == NGX_HTTP_PROXY_ARGS_CONTROL_REWRITE
        || value.len == 0)
    {
        return NGX_OK;
    }

    argument = ngx_array_push(arguments);
    if (argument == NULL) {
        return NGX_ERROR;
    }

    argument->name = rule->name;
    argument->value = value;
    argument->has_equal = 1;
    argument->cleared = 0;
    *changed = 1;

    return NGX_OK;
}


static ngx_int_t
ngx_http_proxy_args_control_rebuild_uri(ngx_http_request_t *r, ngx_str_t *path,
    ngx_array_t *args, ngx_str_t *uri)
{
    size_t                              args_len, len;
    u_char                             *p;
    ngx_uint_t                          i, first;
    ngx_http_proxy_args_control_arg_t  *arg;

    args_len = 0;
    arg = args->elts;

    for (i = 0; i < args->nelts; i++) {
        if (arg[i].cleared) {
            continue;
        }

        args_len += arg[i].name.len + 1;

        if (arg[i].has_equal) {
            args_len += 1 + arg[i].value.len;
        }
    }

    if (args_len) {
        args_len--;
    }

    len = path->len;

    if (args_len) {
        len += 1 + args_len;
    }

    if (len == 0) {
        len = 1;
    }

    uri->data = ngx_pnalloc(r->pool, len);
    if (uri->data == NULL) {
        return NGX_ERROR;
    }

    p = uri->data;

    if (path->len) {
        p = ngx_copy(p, path->data, path->len);
    }

    if (args_len == 0) {
        if (path->len == 0) {
            *p++ = '/';
        }

        uri->len = len;
        return NGX_OK;
    }

    *p++ = '?';

    first = 1;

    for (i = 0; i < args->nelts; i++) {
        if (arg[i].cleared) {
            continue;
        }

        if (!first) {
            *p++ = '&';
        }

        p = ngx_copy(p, arg[i].name.data, arg[i].name.len);

        if (arg[i].has_equal) {
            *p++ = '=';
            p = ngx_copy(p, arg[i].value.data, arg[i].value.len);
        }

        first = 0;
    }

    uri->len = len;

    return NGX_OK;
}


static ngx_int_t
ngx_http_proxy_args_control_match_rule_name(ngx_str_t *name,
    ngx_http_proxy_args_control_rule_t *rule)
{
    ngx_str_t  pattern;

    pattern = rule->name;

    if (rule->wildcard) {
        pattern.len--;

        if (name->len < pattern.len) {
            return NGX_DECLINED;
        }

        if (rule->ignore_case) {
            if (ngx_strncasecmp(name->data, pattern.data, pattern.len) != 0) {
                return NGX_DECLINED;
            }

            return NGX_OK;
        }

        if (ngx_strncmp(name->data, pattern.data, pattern.len) != 0) {
            return NGX_DECLINED;
        }

        return NGX_OK;
    }

    return ngx_http_proxy_args_control_match_name(name, &pattern,
                                                  rule->ignore_case);
}


static ngx_int_t
ngx_http_proxy_args_control_match_name(ngx_str_t *name, ngx_str_t *pattern,
    ngx_flag_t ignore_case)
{
    if (name->len != pattern->len) {
        return NGX_DECLINED;
    }

    if (name->len == 0) {
        return NGX_OK;
    }

    if (ignore_case) {
        if (ngx_strncasecmp(name->data, pattern->data, pattern->len) != 0) {
            return NGX_DECLINED;
        }

        return NGX_OK;
    }

    if (ngx_strncmp(name->data, pattern->data, pattern->len) != 0) {
        return NGX_DECLINED;
    }

    return NGX_OK;
}


static ngx_int_t
ngx_http_proxy_args_control_init(ngx_conf_t *cf)
{
    ngx_http_proxy_filter_pt           *h;
    ngx_http_proxy_filter_main_conf_t  *pmcf;

    pmcf = ngx_http_conf_get_module_main_conf(cf, ngx_http_proxy_filter_module);
    if (pmcf == NULL) {
        return NGX_ERROR;
    }

    h = ngx_array_push(&pmcf->phases[NGX_HTTP_PROXY_REQUEST_FILTER]);
    if (h == NULL) {
        return NGX_ERROR;
    }

    *h = ngx_http_proxy_args_control_filter;

    return NGX_OK;
}


static char *
ngx_http_proxy_args_control_directive(ngx_conf_t *cf, ngx_command_t *cmd,
    void *conf)
{
    ngx_http_proxy_args_control_loc_conf_t  *clcf = conf;

    ngx_str_t                           *arg, *n;
#if !(NGX_EXPR)
    ngx_str_t                            s;
#endif
    ngx_uint_t                           cur;
    ngx_http_compile_complex_value_t     ccv;
    ngx_http_proxy_args_control_rule_t  *rule;

    arg = cf->args->elts;

    if (cf->args->nelts < 3) {
        ngx_conf_log_error(NGX_LOG_EMERG, cf, 0,
                           "\"%V\" requires at least 2 arguments",
                           &cmd->name);
        return NGX_CONF_ERROR;
    }

    if (clcf->rules == NULL) {
        clcf->rules = ngx_array_create(cf->pool, 4,
                                   sizeof(ngx_http_proxy_args_control_rule_t));
        if (clcf->rules == NULL) {
            return NGX_CONF_ERROR;
        }
    }

    rule = ngx_array_push(clcf->rules);
    if (rule == NULL) {
        return NGX_CONF_ERROR;
    }

    ngx_memzero(rule, sizeof(ngx_http_proxy_args_control_rule_t));

#if (NGX_EXPR)
    rule->expr_id = ngx_expr_get_associated_when_id(cf);
#endif

    /* parse operation */

    if (arg[1].len == 3
        && ngx_strncasecmp(arg[1].data, (u_char *) "set", 3) == 0)
    {
        rule->opcode = NGX_HTTP_PROXY_ARGS_CONTROL_SET;

    } else if (arg[1].len == 3
               && ngx_strncasecmp(arg[1].data, (u_char *) "add", 3) == 0)
    {
        rule->opcode = NGX_HTTP_PROXY_ARGS_CONTROL_ADD;

    } else if (arg[1].len == 6
               && ngx_strncasecmp(arg[1].data, (u_char *) "append", 6) == 0)
    {
        rule->opcode = NGX_HTTP_PROXY_ARGS_CONTROL_APPEND;

    } else if (arg[1].len == 7
               && ngx_strncasecmp(arg[1].data, (u_char *) "rewrite", 7) == 0)
    {
        rule->opcode = NGX_HTTP_PROXY_ARGS_CONTROL_REWRITE;

    } else if (arg[1].len == 5
               && ngx_strncasecmp(arg[1].data, (u_char *) "clear", 5) == 0)
    {
        rule->opcode = NGX_HTTP_PROXY_ARGS_CONTROL_CLEAR;

    } else if (arg[1].len == 4
               && ngx_strncasecmp(arg[1].data, (u_char *) "keep", 4) == 0)
    {
        rule->opcode = NGX_HTTP_PROXY_ARGS_CONTROL_KEEP;

    } else if (arg[1].len == 4
               && ngx_strncasecmp(arg[1].data, (u_char *) "pass", 4) == 0)
    {
        rule->opcode = NGX_HTTP_PROXY_ARGS_CONTROL_PASS;

    } else {
        ngx_conf_log_error(NGX_LOG_EMERG, cf, 0,
                           "invalid operation \"%V\"", &arg[1]);
        return NGX_CONF_ERROR;
    }

    cur = 2;

    /* parse -i, -n and -b */

    for ( ;; ) {

        if (cf->args->nelts > cur
            && arg[cur].len == 2
            && ngx_strncmp(arg[cur].data, "-i", 2) == 0)
        {
            rule->ignore_case = 1;
            cur++;
            continue;
        }

        if (cf->args->nelts > cur
            && arg[cur].len == 2
            && ngx_strncmp(arg[cur].data, "-n", 2) == 0)
        {
            rule->next = 1;
            cur++;
            continue;
        }

        if (cf->args->nelts > cur
            && arg[cur].len == 2
            && ngx_strncmp(arg[cur].data, "-b", 2) == 0)
        {
            rule->break_flag = 1;
            cur++;
            continue;
        }

        break;
    }

    /* parse argument name or name_list */

    if (rule->opcode == NGX_HTTP_PROXY_ARGS_CONTROL_KEEP) {

        if (cf->args->nelts <= cur) {
            ngx_conf_log_error(NGX_LOG_EMERG, cf, 0,
                               "\"%V\" keep requires a name list",
                               &cmd->name);
            return NGX_CONF_ERROR;
        }

        for ( /* void */ ; cur < cf->args->nelts; cur++) {

            if (arg[cur].len > 3
                && ngx_strncmp(arg[cur].data, "if=", 3) == 0)
            {
                break;
            }

            if (arg[cur].len > 4
                && ngx_strncmp(arg[cur].data, "if!=", 4) == 0)
            {
                break;
            }

            if (rule->name_list == NULL) {
                rule->name_list = ngx_array_create(cf->pool, 4,
                                                   sizeof(ngx_str_t));
                if (rule->name_list == NULL) {
                    return NGX_CONF_ERROR;
                }
            }

            n = ngx_array_push(rule->name_list);
            if (n == NULL) {
                return NGX_CONF_ERROR;
            }

            *n = arg[cur];
        }

        if (rule->name_list == NULL || rule->name_list->nelts == 0) {
            ngx_conf_log_error(NGX_LOG_EMERG, cf, 0,
                               "\"%V\" keep requires a name list",
                               &cmd->name);
            return NGX_CONF_ERROR;
        }

        if (cur >= cf->args->nelts) {
            ngx_http_proxy_args_control_index(clcf, rule);

            return NGX_CONF_OK;
        }

    } else {

        if (cf->args->nelts <= cur) {
            ngx_conf_log_error(NGX_LOG_EMERG, cf, 0,
                               "\"%V\" requires an argument name", &cmd->name);
            return NGX_CONF_ERROR;
        }

        rule->name = arg[cur];

        rule->wildcard = (rule->name.len != 0
                          && rule->name.data[rule->name.len - 1] == '*');

        if (rule->wildcard) {
            if (rule->opcode != NGX_HTTP_PROXY_ARGS_CONTROL_CLEAR) {
                ngx_conf_log_error(NGX_LOG_EMERG, cf, 0,
                                   "\"%V\" wildcard is only supported by clear",
                                   &cmd->name);
                return NGX_CONF_ERROR;
            }

            if (rule->name.len == 1) {
                rule->opcode = NGX_HTTP_PROXY_ARGS_CONTROL_CLEAR_ALL;
            }
        }

        cur++;

        /* parse and compile value */

        if (rule->opcode != NGX_HTTP_PROXY_ARGS_CONTROL_CLEAR
            && rule->opcode != NGX_HTTP_PROXY_ARGS_CONTROL_CLEAR_ALL
            && rule->opcode != NGX_HTTP_PROXY_ARGS_CONTROL_PASS)
        {
            if (cf->args->nelts <= cur) {
                ngx_conf_log_error(NGX_LOG_EMERG, cf, 0,
                                   "\"%V\" %V requires a value",
                                   &cmd->name, &arg[1]);
                return NGX_CONF_ERROR;
            }

            ngx_memzero(&ccv, sizeof(ngx_http_compile_complex_value_t));

            ccv.cf = cf;
            ccv.value = &arg[cur];
            ccv.complex_value = ngx_palloc(cf->pool,
                                           sizeof(ngx_http_complex_value_t));
            if (ccv.complex_value == NULL) {
                return NGX_CONF_ERROR;
            }

            if (ngx_http_compile_complex_value(&ccv) != NGX_OK) {
                return NGX_CONF_ERROR;
            }

            rule->value = ccv.complex_value;
            cur++;
        }
    }

#if !(NGX_EXPR)
    /* parse if= / if!= */
    if (cf->args->nelts > cur) {

        if (arg[cur].len > 3
            && ngx_strncmp(arg[cur].data, "if=", 3) == 0)
        {
            rule->negative = 0;
            s.len = arg[cur].len - 3;
            s.data = arg[cur].data + 3;

        } else if (arg[cur].len > 4
                   && ngx_strncmp(arg[cur].data, "if!=", 4) == 0)
        {
            rule->negative = 1;
            s.len = arg[cur].len - 4;
            s.data = arg[cur].data + 4;

        } else {
            ngx_conf_log_error(NGX_LOG_EMERG, cf, 0,
                               "invalid parameter \"%V\"", &arg[cur]);
            return NGX_CONF_ERROR;
        }

        ngx_memzero(&ccv, sizeof(ngx_http_compile_complex_value_t));

        ccv.cf = cf;
        ccv.value = &s;
        ccv.complex_value = ngx_palloc(cf->pool,
                                       sizeof(ngx_http_complex_value_t));
        if (ccv.complex_value == NULL) {
            return NGX_CONF_ERROR;
        }

        if (ngx_http_compile_complex_value(&ccv) != NGX_OK) {
            return NGX_CONF_ERROR;
        }

        rule->filter = ccv.complex_value;
        cur++;
    }
#endif

    if (cf->args->nelts > cur) {
        ngx_conf_log_error(NGX_LOG_EMERG, cf, 0,
                           "invalid parameter \"%V\"", &arg[cur]);
        return NGX_CONF_ERROR;
    }

    ngx_http_proxy_args_control_index(clcf, rule);

    return NGX_CONF_OK;
}


static void *
ngx_http_proxy_args_control_create_loc_conf(ngx_conf_t *cf)
{
    ngx_http_proxy_args_control_loc_conf_t  *conf;

    conf = ngx_pcalloc(cf->pool,
                       sizeof(ngx_http_proxy_args_control_loc_conf_t));
    if (conf == NULL) {
        return NULL;
    }

    return conf;
}


static char *
ngx_http_proxy_args_control_merge_loc_conf(ngx_conf_t *cf, void *parent,
    void *child)
{
    ngx_http_proxy_args_control_loc_conf_t  *prev = parent;
    ngx_http_proxy_args_control_loc_conf_t  *conf = child;

    ngx_flag_t                            conditional, ignore_case;
    ngx_uint_t                            i, j, orig_len, prev_len;
    ngx_uint_t                            copy_count, pos;
    ngx_http_proxy_args_control_rule_t   *prev_r, *r;
    ngx_http_proxy_args_control_bitmap_t  disable_map;

    if (conf->rules == NULL || conf->rules->nelts == 0) {
        conf->rules = prev->rules;
        conf->rules_cnt = prev->rules_cnt;

        return NGX_CONF_OK;
    }

    if (prev->rules == NULL || prev->rules->nelts == 0) {
        return NGX_CONF_OK;
    }

    orig_len = conf->rules->nelts;
    prev_len = prev->rules->nelts;

    r = conf->rules->elts;
    prev_r = prev->rules->elts;

    if (ngx_http_proxy_args_control_bitmap_init(&disable_map, prev_len,
                                                cf->pool)
        != NGX_OK)
    {
        return NGX_CONF_ERROR;
    }

    for (i = 0; i < orig_len; i++) {

#if (NGX_EXPR)
        conditional = (r[i].expr_id != NGX_EXPR_NO_WHEN_ID);
#else
        conditional = (r[i].filter != NULL);
#endif

        if (conditional
            || r[i].next
            || r[i].opcode == NGX_HTTP_PROXY_ARGS_CONTROL_KEEP
            || r[i].wildcard)
        {
            continue;
        }

        for (j = 0; j < prev_len; j++) {

            if (prev_r[j].wildcard) {
                continue;
            }

            ignore_case = (r[i].ignore_case || prev_r[j].ignore_case);

            if (ngx_http_proxy_args_control_match_name(&r[i].name,
                                                       &prev_r[j].name,
                                                       ignore_case)
                != NGX_OK)
            {
                continue;
            }

            ngx_http_proxy_args_control_bitmap_set(&disable_map, j);
        }
    }

    copy_count = 0;

    for (j = 0; j < prev_len; j++) {
        if (ngx_http_proxy_args_control_bitmap_isset(&disable_map, j)
            != NGX_OK)
        {
            copy_count++;
        }
    }

    if (copy_count > 0) {
        if (ngx_array_push_n(conf->rules, copy_count) == NULL) {
            return NGX_CONF_ERROR;
        }

        r = conf->rules->elts;
        pos = orig_len;

        for (j = 0; j < prev_len; j++) {
            if (ngx_http_proxy_args_control_bitmap_isset(&disable_map, j)
                != NGX_OK)
            {
                r[pos++] = prev_r[j];
            }
        }
    }

    r = conf->rules->elts;

    for (i = orig_len; i < conf->rules->nelts; i++) {
        ngx_http_proxy_args_control_index(conf, &r[i]);
    }

    return NGX_CONF_OK;
}
