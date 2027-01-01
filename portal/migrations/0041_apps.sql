-- Apps (src/apps.js): the Board's record of every app in the catalog
-- (the repository zyperos-apps), and of every decision about one. The
-- catalog follows it: the Board sets the pull request's status
-- board/decision and writes the stop and left lines. Only new tables: with
-- the setting APPS off nothing writes to them.

-- One row an app, by its id in the catalog (apps/<id>/app.txt).
CREATE TABLE apps (
  id TEXT PRIMARY KEY,
  -- review: the checks or ZyperBot are not done; waiting: the 48 hours;
  -- flagged: a maintainer decides; approved: the status is green, the
  -- catalog merges and publishes; published: in the store; stopped; left;
  -- refused and withdrawn: an app that was never in the store, told no or
  -- taken back by its maker
  state TEXT NOT NULL DEFAULT 'review' CHECK (state IN ('review', 'waiting', 'flagged', 'approved', 'published', 'stopped', 'left', 'refused', 'withdrawn')),
  -- where a flag set aside puts it back (a report on a published app)
  back_state TEXT,
  -- its Board item, made when its checks first pass, in its sender's name
  request_id INTEGER REFERENCES requests(id),
  -- its maker: GitHub's number of the account whose pull request was merged
  -- and published first, and the Board person with that account, when there
  -- is one. Until an app is in the store these are only lent to the sender
  -- of the version being decided, and given up when it is taken back or
  -- refused: opening a pull request holds no id
  maker_github TEXT,
  maker_login TEXT,
  maker_id INTEGER REFERENCES people(id),
  name TEXT,
  source TEXT,
  -- the version being decided: its pull request and that one's last commit
  pr INTEGER,
  head_sha TEXT,
  -- the last report's facts, held to the report's grammar (JSON), the commit
  -- they are for, and the checks' run they came from
  report TEXT,
  report_sha TEXT,
  report_run INTEGER,
  report_at INTEGER,
  -- the commit ZyperBot read, and how often the API gave no answer for it
  reviewed_sha TEXT,
  bot_tries INTEGER NOT NULL DEFAULT 0,
  -- why it is a maintainer's (keys of the fixed list, a comma between)
  flags TEXT,
  -- a step that takes the app to the catalog (a merge, a stop, a leave, an
  -- Undo) holds it until then, so two never run at once; given back when
  -- the step ends, and void after a minute for one that never came back
  busy_until INTEGER,
  -- when the 48 hours end, and the commit they are for
  clock_until INTEGER,
  clock_sha TEXT,
  -- the last board/decision the Board set, and on which commit
  status TEXT,
  status_sha TEXT,
  -- what the store has
  published_build INTEGER,
  published_version TEXT,
  published_commit TEXT,
  published_at INTEGER,
  -- its line in stops.txt, while it has one
  stop_build INTEGER,
  stop_reason TEXT,
  created_at INTEGER NOT NULL,
  updated_at INTEGER NOT NULL
);
CREATE INDEX apps_state ON apps(state);
CREATE INDEX apps_request ON apps(request_id);
CREATE INDEX apps_maker ON apps(maker_github);

-- The catalog's pull requests, as GitHub's events tell them. app_id and kind
-- come with the first run of the checks: what the pull request changes is
-- asked of GitHub, never read from its title or its text.
CREATE TABLE app_pulls (
  number INTEGER PRIMARY KEY,
  app_id TEXT REFERENCES apps(id),
  kind TEXT CHECK (kind IN ('app', 'leave')),
  head_sha TEXT NOT NULL,
  author_github TEXT NOT NULL,
  author_login TEXT,
  state TEXT NOT NULL DEFAULT 'open' CHECK (state IN ('open', 'merged', 'closed')),
  -- the catalog's status `checks`, as the Board last read it from GitHub:
  -- the commit it was seen on, the run it points to, whether it was green,
  -- and when; run_taken: the Board read what it says (at once, or on the
  -- timer's next pass when GitHub did not answer)
  run_id INTEGER,
  run_sha TEXT,
  run_ok INTEGER,
  run_at INTEGER,
  run_taken INTEGER NOT NULL DEFAULT 0,
  merge_sha TEXT,
  merged_at INTEGER,
  -- what was merged, kept here at the merge: the build, the version, the
  -- commit of the source and the source. The publish goes by these, whatever
  -- the app's record holds by then; and until it is published, a merged
  -- pull request holds the app's id
  -- same_commit: another open pull request ends at this one's commit, and
  -- a maintainer sees both; gone with the next commit or the close
  hold TEXT,
  merged_build INTEGER,
  merged_version TEXT,
  merged_commit TEXT,
  merged_source TEXT,
  -- when the store had it (the publish run that held its merge ended well)
  published_at INTEGER,
  created_at INTEGER NOT NULL,
  updated_at INTEGER NOT NULL
);
CREATE INDEX app_pulls_app ON app_pulls(app_id);
CREATE INDEX app_pulls_head ON app_pulls(head_sha);

-- One row a decision: who or what made it, when, what, and why. An Undo
-- marks the row (undone_at, undone_by) and never removes it.
CREATE TABLE app_decisions (
  id INTEGER PRIMARY KEY,
  app_id TEXT NOT NULL REFERENCES apps(id),
  pr INTEGER,
  sha TEXT,
  -- GitHub's number of the account whose pull request it is about: a
  -- maintainer's approval of a version from an account that does not own
  -- the source is found by it for that account's next version
  sender TEXT,
  -- robot: the checks and the clock; zyperbot; maintainer; maker; reporter
  by TEXT NOT NULL CHECK (by IN ('robot', 'zyperbot', 'maintainer', 'maker', 'reporter')),
  person_id INTEGER REFERENCES people(id),
  what TEXT NOT NULL CHECK (what IN ('version', 'checks', 'hold', 'clear', 'flag', 'approve', 'aside', 'refuse', 'stop', 'leave', 'report', 'publish', 'withdraw')),
  why TEXT,
  -- the fixed list's keys this decision rests on (a comma between)
  reasons TEXT,
  -- the state before it, for its Undo
  was TEXT,
  -- what its Undo needs (the stop line it replaced, a report's post, the
  -- comment it wrote), as JSON
  detail TEXT,
  -- ZyperBot's reviews: the model and what it cost (US dollars x 1,000,000)
  model TEXT,
  cost_micro INTEGER,
  created_at INTEGER NOT NULL,
  undone_at INTEGER,
  undone_by INTEGER REFERENCES people(id),
  -- a report, a maintainer's hold, a refusal, or two pull requests found at
  -- the same commit stay open on the app until a maintainer answers it (approves a version, or sets it aside): while one
  -- is open, every version of the app is a maintainer's
  closed_at INTEGER,
  closed_by INTEGER REFERENCES people(id)
);
CREATE INDEX app_decisions_app ON app_decisions(app_id, created_at);
CREATE INDEX app_decisions_by ON app_decisions(by, created_at);
