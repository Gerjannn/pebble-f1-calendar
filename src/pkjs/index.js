// PebbleKit JS: fetches the season schedule from the Jolpica F1 API
// (https://api.jolpi.ca, data CC BY-NC-SA 4.0, non-commercial use), parses it
// on the phone and sends the watch compact binary records, one round per
// message, the next one only after the watch acknowledged the previous.

var circuits = require('./circuits');

var API = 'https://api.jolpi.ca/ergast/f1/';

// DEVELOPMENT ONLY. When set (e.g. 2026), that season's real times are sent
// in place of the requested season, shifted by 52 weeks, to exercise the
// session list before official times exist. Must be null in a release.
var TEST_SOURCE_SEASON = null;
var TEST_SHIFT_SECONDS = 52 * 7 * 24 * 3600;

var CMD_FETCH = 1;
var ST = { READY: 1, BEGIN: 2, RECORD: 3, END: 4, EMPTY: 5, ERROR: 6 };

var EVENT_RACE = 0, EVENT_SPRINT = 1;
var NO_TRACK = 255;
var MAX_SESSIONS = 6;

// Jolpica session keys -> watch session types, in weekend order.
var SESSION_KEYS = [
  ['FirstPractice', 0],
  ['SecondPractice', 1],
  ['ThirdPractice', 2],
  ['SprintQualifying', 3],
  ['SprintShootout', 3],
  ['Sprint', 4],
  ['Qualifying', 5]
];
var TYPE_RACE = 6;

var busy = false;

function send(msg, onOk, onFail, attempt) {
  attempt = attempt || 0;
  Pebble.sendAppMessage(msg, onOk, function () {
    if (attempt < 3) {
      setTimeout(function () { send(msg, onOk, onFail, attempt + 1); }, 500 * (attempt + 1));
    } else if (onFail) {
      onFail();
    }
  });
}

function epoch(date, time, shift) {
  if (!date || !time) return 0;  // not published: TBC, never estimated
  var t = Date.parse(date + 'T' + time);
  if (isNaN(t)) return 0;
  return Math.floor(t / 1000) + shift;
}

function shiftedDate(date, shift) {
  var d = new Date(Date.parse(date + 'T12:00:00Z') + shift * 1000);
  return [d.getUTCMonth() + 1, d.getUTCDate()];
}

// UTF-8 bytes of s, cut at a character boundary to at most max bytes, plus NUL.
function cstr(s, max) {
  var out = [];
  var str = unescape(encodeURIComponent(s || ''));
  for (var i = 0; i < str.length; i++) {
    var c = str.charCodeAt(i);
    var len = c < 0x80 ? 1 : c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : 2;
    if ((c & 0xC0) === 0x80) continue;  // continuation bytes are copied below
    if (out.length + len > max) break;
    for (var k = 0; k < len; k++) out.push(str.charCodeAt(i + k));
  }
  out.push(0);
  return out;
}

function u32(v) {
  return [v & 0xFF, (v >>> 8) & 0xFF, (v >>> 16) & 0xFF, (v >>> 24) & 0xFF];
}

// Record format v1, see src/c/data.c.
function buildRecord(race, shift) {
  var sessions = [];
  SESSION_KEYS.forEach(function (k) {
    var s = race[k[0]];
    if (s && sessions.every(function (x) { return x.type !== k[1]; })) {
      sessions.push({ type: k[1], t: epoch(s.date, s.time, shift) });
    }
  });
  sessions.push({ type: TYPE_RACE, t: epoch(race.date, race.time, shift) });
  // Weekend order, by start time when both are known.
  sessions.sort(function (a, b) {
    if (a.t && b.t) return a.t - b.t;
    return a.type - b.type;
  });
  sessions = sessions.slice(0, MAX_SESSIONS);

  var sprint = !!(race.Sprint || race.SprintQualifying || race.SprintShootout);
  var cid = race.Circuit && race.Circuit.circuitId;
  var track = circuits.trackIndex.hasOwnProperty(cid) ? circuits.trackIndex[cid] : NO_TRACK;
  var first = race.FirstPractice ? race.FirstPractice.date : race.date;
  var start = shiftedDate(first, shift);
  var end = shiftedDate(race.date, shift);

  var bytes = [parseInt(race.round, 10) & 0xFF, sprint ? EVENT_SPRINT : EVENT_RACE, track,
               start[0], start[1], end[0], end[1], sessions.length];
  sessions.forEach(function (s) { bytes = bytes.concat([s.type], u32(s.t)); });
  bytes = bytes.concat(cstr(race.raceName, 31), cstr(race.Circuit && race.Circuit.circuitName, 39));
  return { bytes: bytes, circuitId: cid, round: race.round };
}

function fetchSeason(season) {
  if (busy) return;
  busy = true;
  var source = TEST_SOURCE_SEASON || season;
  var shift = TEST_SOURCE_SEASON ? TEST_SHIFT_SECONDS * (season - TEST_SOURCE_SEASON) : 0;
  var done = function () { busy = false; };
  var fail = function (why) {
    console.log('Fetch failed: ' + why);
    send({ STATUS: ST.ERROR, SEASON: season }, done, done);
  };

  var xhr = new XMLHttpRequest();
  xhr.open('GET', API + source + '.json?limit=100', true);
  xhr.timeout = 20000;
  xhr.onload = function () {
    if (xhr.status !== 200) return fail('HTTP ' + xhr.status);
    var races;
    try {
      races = JSON.parse(xhr.responseText).MRData.RaceTable.Races;
    } catch (e) {
      return fail('bad JSON');
    }
    if (!races || races.length === 0) {
      console.log('Season ' + season + ': no rounds published yet');
      return send({ STATUS: ST.EMPTY, SEASON: season }, done, done);
    }
    var records = [];
    races.forEach(function (r) {
      try {
        records.push(buildRecord(r, shift));
      } catch (e) {
        console.log('Skipping round ' + r.round + ': ' + e);
      }
    });
    records = records.slice(0, 30);
    records.forEach(function (r) {
      if (r.bytes[2] === NO_TRACK) console.log('Round ' + r.round + ': unknown circuit ' + r.circuitId);
    });
    console.log('Season ' + season + ': sending ' + records.length + ' rounds');
    var i = 0;
    var next = function () {
      if (i >= records.length) {
        return send({ STATUS: ST.END, SEASON: season, TOTAL: records.length }, done, done);
      }
      var idx = i++;
      send({ STATUS: ST.RECORD, INDEX: idx, DATA: records[idx].bytes }, next, done);
    };
    send({ STATUS: ST.BEGIN, SEASON: season, TOTAL: records.length }, next, done);
  };
  xhr.onerror = function () { fail('network'); };
  xhr.ontimeout = function () { fail('timeout'); };
  xhr.send();
}

Pebble.addEventListener('ready', function () {
  send({ STATUS: ST.READY });
});

Pebble.addEventListener('appmessage', function (e) {
  var p = e.payload || {};
  if (p.CMD === CMD_FETCH) fetchSeason(p.SEASON);
});
