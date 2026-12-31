/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* What the launcher can do, without any window: settings, saves, the game's files, starting the game.
 * Every function answers with JSON text; a failure is an Error, its text is shown to the player. */
#pragma once
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

struct Error : std::runtime_error { using std::runtime_error::runtime_error; };

std::string  utf8(const std::wstring& w);
std::wstring wide(const std::string& s);
std::string  jstr(const std::string& s);              /* a JSON string */

namespace backend {
void        init();                                      /* finds the game folder; writes the first settings.ini */
std::string state();
struct Screen { std::string id, name; int x = 0, y = 0, w = 0, h = 0, hz = 0; bool main = false; };
std::vector<Screen> screens();      /* the connected ones, from left to right */
std::string language();     /* of the pages: en, ar, fr, es, de, tr */
std::string set(const std::string& name, const std::string& value);     /* "" = back to the default */
std::string saves();
std::string save_keep(const std::string& name);
std::string save_use(const std::string& name);
std::string save_import(const std::filesystem::path& folder);
std::string save_story(int slot, int events);
std::string save_unlock();
std::string save_undo();
std::string crosshairs();                                /* the player's own crosshairs (src/crosshair.cpp), name and text */
std::string crosshair_save(const std::string& name, const std::string& text, bool fresh);
std::string crosshair_delete(const std::string& name);
std::string arenas();                                    /* the designs of the Arena Designer (src/arena.cpp), name and text */
std::string arena_save(const std::string& name, const std::string& text, bool fresh);     /* fresh: a new one, never over another */
std::string arena_delete(const std::string& name);
std::string arena_edit(const std::string& map);          /* starts the game in a match on that map, with the editor open */
std::string arena_places(const std::string& map);        /* the objects, pick-ups and way points of a map */
std::string arena_plan(const std::string& map);          /* its pictures from above, made in build\plans when they are not there yet (map_plan.h) */
bool plan_file(const std::wstring& name, std::vector<char>& out);      /* one of these pictures, for the page */
std::string arena_import(const std::filesystem::path& p);
void        arena_export(const std::string& name, const std::filesystem::path& to);
std::string trophies();                                  /* the title's own set (src/trophy_set.h) with what is unlocked; a hidden one that is locked comes without its words */
bool trophy_file(const std::wstring& name, std::vector<char>& out);      /* <id>.png, out of the player's own file */
bool trophy_news();                                      /* has what is unlocked changed since the last question? */
/* Profiles of settings (profiles.cpp): each is a line of text, SYP1:..., which is also the code to share. */
std::string profiles();
std::string profile_save(const std::string& name, bool over);      /* the settings as they are */
std::string profile_rename(const std::string& name, const std::string& to);
std::string profile_delete(const std::string& name);
std::string profile_text(const std::string& name);
std::string profile_look(const std::string& code);       /* what it would change; throws when anything in it is not right */
std::string profile_add(const std::string& code);        /* into the list; answers with its name there */
std::string profile_use(const std::string& code, const std::string& groups);     /* groups: graphics,controls,hud,performance; what was there is kept as "Settings before" */
void        profile_export(const std::string& name, const std::filesystem::path& to);
std::string profile_file(const std::filesystem::path& from);
std::string records();                                   /* finished story events and their times */
std::string replays();                                   /* the recorded matches (src/replay_file.cpp) */
std::string replay_play(const std::string& name, bool kept);
std::string replay_keep(const std::string& name);       /* the game does not delete it any more */
std::string replay_rename(const std::string& name, const std::string& to);
std::string replay_delete(const std::string& name, bool kept);
std::string replay_import(const std::filesystem::path& from);
std::filesystem::path replay_path(const std::string& name, bool kept);
std::string mods();                                      /* the folders in mods\\, read by src/mods.cpp */
std::string mod_install(const std::filesystem::path& zip);
std::string mod_delete(const std::string& name);
std::string report(const std::string& words);           /* reports\\report-<time>.zip: logs, this PC, settings; no names, folders of the player or addresses */
/* A report that is made by itself: something went wrong. The page asks what is new (made_report: "null" or {kind, text, file}); nothing is sent. */
void        report_by_itself(const std::string& kind, const std::string& text);      /* game, start, job, update, launcher; waits until it is packed */
bool        report_waiting();
std::string made_report();
std::filesystem::path report_path(const std::string& name);
std::string game_verdict(const std::string& log, unsigned long code, bool running);     /* what went wrong, "" = nothing */
void        game_over(unsigned long code);               /* the game has ended: a report if it did not end as it should */
void        game_goes_on(unsigned long long ms);         /* it has been running for that long: is there a picture? */
void        look_back();                                 /* at the start: did the launcher crash, or the game without us? */
void        crashed(const char* what, const void* at);   /* writes down where this program crashed, for look_back; uses nothing that may be broken */
std::string without_names(std::string text, const std::string& folder, const std::string& home, const std::string& user, const std::string& pc);
std::string verify();
std::string check_copy(const std::filesystem::path& p);  /* an ISO or a folder the player picked */
std::string play();
int         prepare(const std::string& source, const std::string& eboot, const std::vector<std::string>& more, const std::function<void(const std::string&)>& say);     /* the whole set-up without a window; 0 = done */
int         play_and_wait(const std::function<void(const std::string&)>& say);     /* the game's exit code once it is over */
bool        running(unsigned long* exit_code = nullptr); /* the game; exit_code: of the one we started, once it is over */
std::filesystem::path place(const std::string& what);    /* a folder or file to show in Explorer */
/* One long job at a time, in a program of its own: "shaders" (all of them made ahead), "setup" (from the player's files to
 * the finished game; options: source, eboot, keys) or "build". job(): how it goes, "null" when there was none. */
void        job_start(const std::string& what, const std::vector<std::string>& options);
void        job_stop();
bool        working();
std::string job();
bool        job_news();                                  /* has it changed since the last job()? */
std::string shaders_ready();                             /* "ready", "stale", "never" or "failed" */
std::string tools();                                     /* the programs the setup needs */
void        install(const std::string& tool);            /* in a console the player can see */
std::string check_eboot(const std::filesystem::path& p);
/* Updates of the project itself (update.cpp; the address and the key: version.h). */
std::string update_mode();                               /* "off", "source" (made with git) or "on" */
std::string update_check();
std::string update_install();                            /* afterwards the launcher must start again */
void        update_recover();
/* The installer is this same program with a release behind it (tools/make_release.py). */
std::string setup_info();                                /* "null", or the version and the folder it proposes */
std::string setup_folder(const std::filesystem::path& p);  /* can it go there? */
void        setup_install(const std::filesystem::path& folder, bool shortcut);
void        update_test(const std::string& url, const std::string& key);     /* tests only: another address, http on this PC too */
bool        update_path_ok(const std::string& p);
/* The account on our server (account.cpp). what: status, name, register, login, me, logout, change or delete; json: a flat object. */
std::string online(const std::string& what, const std::string& json);
bool        signed_in();
std::string online_ticket();
void        online_results();                            /* sends what is new in online.txt; may throw: later again */
void        invitations(bool on);
std::string invited(const std::string& link);
std::string pings(const std::string& to);                /* "10.77.x.y 10.77.x.y": what is known of the way to these players, {"10.77.x.y":ms}; measured by a copy of the game without a window as long as somebody asks */
void        pings_end();
bool        account_tested();                            /* the page is being tried against a service on this PC: nothing goes to the real server */
std::string online_play(const std::string& go);          /* starts the game: quick, host or join:10.77.x.y */
void        account_test(const std::string& host, int port, const std::string& cert);     /* tests only: another server */
/* bench.cpp */
std::string bench();                                     /* the results, newest first, and what this PC can do */
std::string bench_start();
std::string bench_plans(const std::string& name, double rate);      /* recommended settings from that result */
std::string bench_apply(const std::string& name, double rate, const std::string& which);
std::string bench_words(const std::string& name);        /* as text, to copy */
std::string bench_delete(const std::string& name);
bool        bench_news();                                /* a run has ended since the last question */

/* shared by the files */
std::filesystem::path root();
std::filesystem::path here();                            /* the folder of settings.ini */
std::map<std::string, std::string> settings_now();
void        settings_change(const std::map<std::string, std::string>& change);     /* all at once; "" = back to the default */
std::filesystem::path safe_name(const std::string& name);
bool        can_upscale(const std::string& which);
bool        has_hd();
std::string play_bench(const std::filesystem::path& out);
std::map<std::string, std::string> this_pc();
void        bench_over();                                /* the game has ended: were there numbers to fetch? */
bool        profile_set(const std::map<std::string, std::string>& change);      /* checked like a profile; the settings of now are kept as "Settings before" */
void        set_root(const std::filesystem::path& p);
std::optional<std::string> slurp(const std::filesystem::path& p, size_t most = 64u << 20);
void        write_whole(const std::filesystem::path& p, const std::string& data);
std::string sha256(const std::string& data);
void        unpack(const std::wstring& zip, const std::wstring& into);
}
