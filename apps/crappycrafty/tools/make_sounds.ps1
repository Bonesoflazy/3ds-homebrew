# Makes Crappy Crafty's sounds (all synthesized, nothing sampled), 22050 Hz mono Ogg Vorbis, in romfs/audio/:
#   ambient/  wind, cave                            seamless loops: above ground, and deep in the dark
#   eerie/    groan, knock, sigh, rumble, drip      rare distant sounds, mostly underground and at night
#   music/    hollow, lanterns, old_roads           sparse, quiet piano pieces, played now and then
#   steps/    grass, stone, wood, gravel, sand, snow 1-3   footsteps, also digging, breaking and placing
#   fx/       splash, hurt, eat, pop, fizz, glass1, glass2, sleep
# Made as WAVs in a temp folder, then ffmpeg (libvorbis) packs them into .ogg. Needs ffmpeg on the PATH
# (winget install Gyan.FFmpeg). Run from Git Bash in apps/crappycrafty:
#   powershell -ExecutionPolicy Bypass -File tools/make_sounds.ps1
# It overwrites only these files. Same seeds = the same sounds every time. (The filters, loops and the wood, grass
# and stone steps come from I Just Hit My Head's tools/make_sounds.ps1.)
param([string]$Out = "romfs\audio")

$code = @'
using System;
using System.IO;
using System.Collections.Generic;

public static class Snd {
	public const int R = 22050;
	static Random rng = new Random(1);
	static double N() { return rng.NextDouble() * 2 - 1; }
	static double U(double a, double b) { return a + (b - a) * rng.NextDouble(); }
	const double TAU = 2 * Math.PI;

	class LP { double a, y; public LP(double fc) { Set(fc); } public void Set(double fc) { a = 1 - Math.Exp(-TAU * fc / R); } public double Run(double x) { y += a * (x - y); return y; } }
	class HP { LP lp; public HP(double fc) { lp = new LP(fc); } public double Run(double x) { return x - lp.Run(x); } }
	class BP {
		double b0, b2, a1, a2, x1, x2, y1, y2;
		public BP(double f, double q) { Set(f, q); }
		public void Set(double f, double q) {
			double w = TAU * f / R, al = Math.Sin(w) / (2 * q), a0 = 1 + al;
			b0 = al / a0; b2 = -al / a0; a1 = -2 * Math.Cos(w) / a0; a2 = (1 - al) / a0;
		}
		public double Run(double x) { double y = b0 * x + b2 * x2 - a1 * y1 - a2 * y2; x2 = x1; x1 = x; y2 = y1; y1 = y; return y; }
	}

	static void Wav(string path, float[] d) {
		using (FileStream fs = new FileStream(path, FileMode.Create))
		using (BinaryWriter w = new BinaryWriter(fs)) {
			int n = d.Length;
			w.Write(new byte[] { 82, 73, 70, 70 }); w.Write(36 + n * 2); w.Write(new byte[] { 87, 65, 86, 69 });
			w.Write(new byte[] { 102, 109, 116, 32 }); w.Write(16); w.Write((short)1); w.Write((short)1); w.Write(R);
			w.Write(R * 2); w.Write((short)2); w.Write((short)16);
			w.Write(new byte[] { 100, 97, 116, 97 }); w.Write(n * 2);
			foreach (float f in d) w.Write((short)Math.Round(Math.Max(-1.0, Math.Min(1.0, f)) * 32767));
		}
	}
	static void Normalize(float[] d, double peak) {
		double m = 1e-9; foreach (float f in d) m = Math.Max(m, Math.Abs(f));
		for (int i = 0; i < d.Length; i++) d[i] = (float)(d[i] * peak / m);
	}
	static void FadeEnd(float[] b, double sec) {
		int f = (int)(sec * R);
		for (int i = 0; i < f && i < b.Length; i++) b[b.Length - 1 - i] *= (float)i / f;
	}
	// buf holds L + X samples; the last X are crossfaded over the first X, so the result (L) loops without a seam.
	static float[] Loop(float[] buf, int L, int X) {
		float[] o = new float[L];
		for (int f = 0; f < L; f++) {
			double v = buf[f];
			if (f < X) { double w = (double)f / X; v = v * Math.Sin(w * Math.PI / 2) + buf[L + f] * Math.Cos(w * Math.PI / 2); }
			o[f] = (float)v;
		}
		return o;
	}
	static double Q(double f, double L) { return Math.Round(f * L) / L; }   // whole cycles per loop: no seam

	// A small Freeverb-style room: 8 damped combs and 4 all-passes. size 0-1, damp 0-1, mix = how much is added.
	static float[] Reverb(float[] x, double size, double damp, double mix, double tail) {
		int n = x.Length + (int)(tail * R);
		float[] o = new float[n];
		int[] cl = { 778, 808, 745, 711, 638, 678, 594, 558 }, al = { 278, 220, 170, 112 };
		double fb = 0.7 + 0.28 * size;
		double[] wet = new double[n];
		foreach (int L in cl) {
			double[] buf = new double[L]; int p = 0; double st = 0;
			for (int i = 0; i < n; i++) {
				double input = i < x.Length ? x[i] : 0, y = buf[p];
				st = y * (1 - damp) + st * damp;
				buf[p] = input * 0.015 + st * fb;
				if (++p >= L) p = 0;
				wet[i] += y;
			}
		}
		foreach (int L in al) {
			double[] buf = new double[L]; int p = 0;
			for (int i = 0; i < n; i++) {
				double b = buf[p], y = -wet[i] + b;
				buf[p] = wet[i] + b * 0.5;
				if (++p >= L) p = 0;
				wet[i] = y;
			}
		}
		for (int i = 0; i < n; i++) o[i] = (float)((i < x.Length ? x[i] : 0) + wet[i] * mix);
		return o;
	}

	// ---- ambient loops ----------------------------------------------------------------------------------------

	// Wind over open land: a low, breathy rush that swells in slow gusts, a faint whistle on the strongest.
	static float[] Wind(int sec) {
		int L = sec * R, X = 3 * R, n = L + X;
		float[] b = new float[n];
		LP lo = new LP(300), mid = new LP(900); BP whistle = new BP(700, 12);
		double p1 = U(0, TAU), p2 = U(0, TAU);
		for (int i = 0; i < n; i++) {
			double t = (double)i / R;
			double gust = 0.45 + 0.3 * Math.Sin(TAU * t / (sec / 2.0) + p1) + 0.25 * Math.Sin(TAU * t / (sec / 5.0) + p2);
			gust = Math.Max(0.1, gust);
			mid.Set(500 + 700 * gust); whistle.Set(620 + 260 * gust, 12);
			double x = N();
			b[i] = (float)(lo.Run(x) * 1.6 + mid.Run(x) * 0.7 * gust + whistle.Run(x) * 0.5 * gust * gust * gust) * (float)gust;
		}
		float[] o = Loop(b, L, X); Normalize(o, 0.5); return o;
	}

	// Deep underground: a low rumble, a slow beating hum below hearing's floor, stray drips far off.
	static float[] Cave(int sec) {
		int L = sec * R, X = 3 * R, n = L + X;
		float[] b = new float[n];
		LP deep = new LP(80), air = new LP(350);
		double h1 = Q(41.2, sec), h2 = Q(41.9, sec), h3 = Q(61.7, sec);
		for (int i = 0; i < n; i++) {
			double t = (double)i / R;
			double hum = 0.22 * Math.Sin(TAU * h1 * t) + 0.18 * Math.Sin(TAU * h2 * t) + 0.07 * Math.Sin(TAU * h3 * t);
			b[i] = (float)(deep.Run(N()) * 5.0 + air.Run(N()) * 0.25 * (0.7 + 0.3 * Math.Sin(TAU * t / (sec / 3.0))) + hum);
		}
		float[] drips = new float[n];
		for (double t = U(1, 3); t < (double)L / R - 1; t += U(2.5, 6)) {
			int s0 = (int)(t * R); double f0 = U(900, 1500), amp = U(0.08, 0.2);
			for (int j = 0; j < (int)(0.05 * R) && s0 + j < n; j++) {
				double tt = (double)j / R, f = f0 * (1 + tt / 0.03);
				drips[s0 + j] += (float)(amp * Math.Sin(TAU * f * tt) * Math.Exp(-tt / 0.012));
			}
		}
		float[] wet = Reverb(drips, 0.9, 0.4, 2.5, 0);
		for (int i = 0; i < n; i++) b[i] += wet[i];
		float[] o = Loop(b, L, X); Normalize(o, 0.5); return o;
	}

	// ---- eerie one-shots: heard rarely, as if from somewhere far off in the dark ---------------------------------

	static float[] Groan() {   // a long low moan that bends downward, like old stone settling
		int n = (int)(4.5 * R);
		float[] b = new float[n];
		BP body = new BP(120, 6); LP lp = new LP(500); double ph = 0, ph2 = 0;
		for (int i = 0; i < n; i++) {
			double t = (double)i / R, u = t / 4.5;
			double f = 62 - 18 * u + 3 * Math.Sin(TAU * 0.7 * t), e = Math.Sin(Math.PI * Math.Min(1, t / 3.8)) * Math.Min(1, t / 0.6);
			ph += TAU * f / R; ph2 += TAU * f * 1.51 / R;
			double saw = Math.Sin(ph) + 0.5 * Math.Sin(2 * ph) + 0.25 * Math.Sin(3 * ph) + 0.3 * Math.Sin(ph2);
			body.Set(f * 2.2, 4);
			b[i] = (float)(lp.Run(saw * 0.6 + body.Run(N()) * 3) * Math.Max(0, e));
		}
		float[] o = Reverb(b, 0.95, 0.6, 1.6, 2.5); Normalize(o, 0.6); FadeEnd(o, 0.5); return o;
	}
	static float[] Knock() {   // three hollow knocks somewhere in the rock, then silence
		int n = (int)(1.6 * R);
		float[] b = new float[n];
		double[] at = { 0.0, 0.42, 1.05 }, amp = { 1.0, 0.8, 0.55 };
		for (int k = 0; k < 3; k++) {
			BP m1 = new BP(170, 7), m2 = new BP(390, 6); int s0 = (int)(at[k] * R);
			for (int j = 0; j < (int)(0.4 * R) && s0 + j < n; j++) {
				double t = (double)j / R, x = t < 0.006 ? N() * Math.Exp(-t / 0.002) : 0;
				b[s0 + j] += (float)((m1.Run(x) * 14 + m2.Run(x) * 6) * amp[k]);
			}
		}
		LP lp = new LP(900); for (int i = 0; i < n; i++) b[i] = (float)lp.Run(b[i]);
		float[] o = Reverb(b, 0.97, 0.5, 2.2, 3.0); Normalize(o, 0.55); FadeEnd(o, 0.6); return o;
	}
	static float[] Sigh() {    // air pulled through a long tunnel: rises, then falls away
		int n = (int)(4.0 * R);
		float[] b = new float[n];
		BP bp = new BP(400, 3), bp2 = new BP(800, 8);
		for (int i = 0; i < n; i++) {
			double t = (double)i / R, u = t / 4.0, e = Math.Pow(Math.Sin(Math.PI * u), 2);
			double f = 350 + 500 * Math.Sin(Math.PI * Math.Min(1, u * 1.3));
			bp.Set(f, 3); bp2.Set(f * 1.98, 9);
			double x = N();
			b[i] = (float)((bp.Run(x) + bp2.Run(x) * 0.6) * e);
		}
		float[] o = Reverb(b, 0.9, 0.5, 1.0, 2.0); Normalize(o, 0.5); FadeEnd(o, 0.5); return o;
	}
	static float[] Rumble() {  // a distant rumble, and a trickle of small stones after it
		int n = (int)(3.5 * R);
		float[] b = new float[n];
		LP lp = new LP(70), lp2 = new LP(160);
		for (int i = 0; i < n; i++) {
			double t = (double)i / R, e = Math.Min(1, t / 0.4) * Math.Exp(-Math.Max(0, t - 0.6) / 0.9);
			b[i] = (float)((lp.Run(N()) * 9 + lp2.Run(N()) * 2) * e);
		}
		for (double t = 1.2; t < 3.0; t += U(0.04, 0.25)) {
			int s0 = (int)(t * R); BP bp = new BP(U(1500, 3500), 5); double a = U(0.05, 0.2) * Math.Exp(-(t - 1.2) / 0.8);
			for (int j = 0; j < (int)(0.03 * R) && s0 + j < n; j++) b[s0 + j] += (float)(bp.Run(j < 30 ? N() : 0) * a * 6);
		}
		float[] o = Reverb(b, 0.9, 0.5, 1.2, 2.0); Normalize(o, 0.6); FadeEnd(o, 0.5); return o;
	}
	static float[] Drip() {    // one drop into a pool in a huge, empty cave
		int n = (int)(0.3 * R);
		float[] b = new float[n];
		for (int j = 0; j < (int)(0.06 * R); j++) {
			double t = (double)j / R, f = 1100 * (1 + t / 0.025);
			b[j] += (float)(Math.Sin(TAU * f * t) * Math.Exp(-t / 0.015));
		}
		float[] o = Reverb(b, 0.98, 0.3, 3.0, 3.5); Normalize(o, 0.5); FadeEnd(o, 0.8); return o;
	}

	// ---- music: a soft, sparse piano in a big room ----------------------------------------------------------

	static double Midi(int m) { return 440 * Math.Pow(2, (m - 69) / 12.0); }
	static void Piano(float[] b, double t0, int note, double vel, double len) {
		double f = Midi(note);
		int s0 = (int)(t0 * R), n = (int)((len + 1.5) * R);
		double dec = 3.2 * Math.Pow(2, -(note - 60) / 24.0);        // low notes ring longer
		LP hammer = new LP(1200 + note * 20);
		for (int j = 0; j < n && s0 + j < b.Length; j++) {
			double t = (double)j / R, v = 0;
			for (int k = 1; k <= 6; k++) {
				double fk = f * k * Math.Sqrt(1 + 0.0004 * k * k);
				if (fk > 7000) break;
				v += Math.Sin(TAU * fk * t) * Math.Pow(k, -1.4) * Math.Exp(-t * k * 0.7 / dec);
			}
			double a = Math.Min(1, t / 0.005), rel = t > len ? Math.Exp(-(t - len) / 0.3) : 1;
			double h = t < 0.01 ? hammer.Run(N()) * 0.4 * Math.Exp(-t / 0.003) : 0;
			b[s0 + j] += (float)((v * a + h) * rel * vel);
		}
	}
	// A piece: bars of chords (lowest note first); each bar a low dyad, a few rising chord tones, and the melody
	// notes given as (bar, beat, note, beats). Soft, slow, with long rests: the mood of quiet old block games.
	static float[] Piece(double bpm, int[][] chords, double[] mel, int seed) {
		rng = new Random(seed);
		double beat = 60.0 / bpm; int bars = chords.Length;
		int n = (int)((bars * 4 * beat + 4) * R);
		float[] b = new float[n];
		for (int bar = 0; bar < bars; bar++) {
			int[] c = chords[bar]; double t = bar * 4 * beat;
			if (c.Length == 0) continue;
			Piano(b, t, c[0] - 12, 0.34, 4 * beat);
			if (c.Length > 2) Piano(b, t + 0.02, c[2] - 12, 0.2, 4 * beat);
			double[] when = { 1, 1.5, 2.5 };
			for (int k = 0; k < when.Length; k++) {
				if (rng.NextDouble() < 0.25) continue;               // leave gaps
				Piano(b, t + when[k] * beat + U(0, 0.03), c[(k + 1) % c.Length], U(0.1, 0.16), 1.5 * beat);
			}
		}
		for (int i = 0; i + 3 < mel.Length; i += 4)
			Piano(b, (mel[i] * 4 + mel[i + 1]) * beat + U(0, 0.02), (int)mel[i + 2], U(0.24, 0.3), mel[i + 3] * beat);
		LP soft = new LP(3200);
		for (int i = 0; i < n; i++) b[i] = (float)soft.Run(b[i]);
		float[] o = Reverb(b, 0.86, 0.45, 0.9, 0);
		Normalize(o, 0.6); FadeEnd(o, 2.5); return o;
	}
	static int[] C(params int[] a) { return a; }
	static float[] Hollow() {      // D minor, 64 bpm
		int[][] ch = { C(50, 57, 62, 65, 69), C(46, 53, 57, 62, 65), C(53, 60, 65, 69, 72), C(48, 55, 60, 62, 67),
		               C(50, 57, 62, 65, 69), C(43, 50, 55, 58, 62), C(46, 53, 58, 62, 65), C(45, 52, 57, 61, 64),
		               C(50, 57, 62, 65, 69), C(46, 53, 57, 62, 65), C(43, 50, 55, 58, 62), C(45, 52, 57, 61, 64), C(50, 57, 62, 65, 69) };
		double[] mel = { 0,2,74,2,  1,1,72,1, 1,2,69,3,  2,3,72,1, 3,0,74,2, 3,2,76,2,  4,1,77,2, 4,3,76,1,  5,0,74,4,
		                 6,2,70,2,  7,0,69,2, 7,2,73,2,  8,1,74,3,  9,2,77,2,  10,0,74,2, 10,2,70,2,  11,1,73,3,  12,0,74,4 };
		return Piece(64, ch, mel, 31);
	}
	static float[] Lanterns() {    // F with a raised fourth now and then, 70 bpm
		int[][] ch = { C(53, 60, 64, 67, 69), C(55, 59, 62, 67, 71), C(52, 59, 64, 67, 71), C(57, 64, 67, 72, 76),
		               C(53, 60, 64, 67, 69), C(55, 59, 62, 67, 71), C(57, 60, 64, 69, 72), C(57, 60, 64, 69, 72),
		               C(50, 57, 60, 65, 69), C(55, 59, 62, 67, 71), C(48, 55, 60, 64, 67), C(53, 60, 64, 69, 72) };
		double[] mel = { 0,0,72,2, 0,2,76,2,  1,0,74,1, 1,1,71,3,  2,2,67,2,  3,0,69,3,
		                 4,1,72,1, 4,2,76,1, 4,3,79,3,  5,2,78,2,  6,0,76,4,  7,2,72,2,
		                 8,1,74,2, 8,3,77,1,  9,0,74,3,  10,0,72,2, 10,2,67,2,  11,0,69,4 };
		return Piece(70, ch, mel, 32);
	}
	static float[] OldRoads() {    // A minor, slow, 58 bpm
		int[][] ch = { C(45, 52, 57, 60, 64), C(41, 48, 53, 57, 60), C(48, 55, 60, 64, 67), C(43, 50, 55, 59, 62),
		               C(45, 52, 57, 60, 64), C(41, 48, 53, 57, 60), C(40, 47, 52, 57, 59), C(40, 47, 52, 56, 59),
		               C(45, 52, 57, 60, 64), C(41, 48, 53, 57, 60), C(43, 50, 55, 59, 62), C(45, 52, 57, 60, 64) };
		double[] mel = { 0,1,64,2, 0,3,67,1,  1,0,69,3,  2,0,67,2, 2,2,64,2,  3,1,62,3,
		                 4,1,60,2, 4,3,64,1,  5,0,65,3,  6,1,64,2, 6,3,62,1,  7,0,64,4,
		                 9,0,69,2, 9,2,72,2,  10,0,71,3,  11,0,69,4 };
		return Piece(58, ch, mel, 33);
	}

	// ---- footsteps (also digging, breaking and placing, at other pitches and loudness) -------------------------

	static float[] Step(string kind, int v) {
		rng = new Random(100 + v * 7 + kind.Length * 31);
		double sc = 1 + (v - 1) * 0.06;
		int n = (int)(0.3 * R);
		float[] b = new float[n];
		if (kind == "grass") {
			HP hp = new HP(1600); LP lp = new LP(7000);
			for (int i = 0; i < n; i++) {
				double t = (double)i / R;
				double e = Math.Min(1, t / 0.004) * Math.Exp(-t / (0.045 * sc)) + 0.5 * (t > 0.06 ? Math.Exp(-(t - 0.06) / 0.04) : 0);
				double x = N() + (rng.NextDouble() < 0.03 ? N() * 3 : 0);
				b[i] = (float)(lp.Run(hp.Run(x)) * e);
			}
		} else if (kind == "stone") {
			BP scrape = new BP(3000 * sc, 1.5);
			for (int i = 0; i < n; i++) {
				double t = (double)i / R;
				double v2 = N() * Math.Exp(-t / 0.002) + 0.6 * Math.Sin(TAU * 115 * sc * t) * Math.Exp(-t / 0.03) +
				            0.4 * scrape.Run(N()) * Math.Exp(-t / 0.04);
				if (t > 0.05) v2 += 0.4 * N() * Math.Exp(-(t - 0.05) / 0.002) + 0.25 * Math.Sin(TAU * 150 * t) * Math.Exp(-(t - 0.05) / 0.02);
				b[i] = (float)v2;
			}
		} else if (kind == "wood") {
			double[] mf = { 140, 225, 330, 470, 640, 880 }, mg = { 0.8, 1.0, 0.9, 0.7, 0.45, 0.25 }, mq = { 3.5, 4, 4.5, 5, 5, 5 };
			BP[] modes = new BP[mf.Length];
			for (int m = 0; m < mf.Length; m++) modes[m] = new BP(mf[m] * sc * U(0.95, 1.05), mq[m]);
			LP muffle = new LP(2600), scuffLp = new LP(1800);
			for (int i = 0; i < n; i++) {
				double t = (double)i / R, x = 0;
				if (t < 0.012) x += N() * Math.Exp(-t / 0.004);
				if (t >= 0.05 && t < 0.062) x += 0.45 * N() * Math.Exp(-(t - 0.05) / 0.004);
				double body = 0;
				for (int m = 0; m < mf.Length; m++) body += mg[m] * modes[m].Run(x);
				b[i] = (float)muffle.Run(body * 10 + 0.12 * Math.Sin(TAU * 85 * sc * t) * Math.Exp(-t / 0.018) + 0.05 * scuffLp.Run(N()) * Math.Exp(-t / 0.05));
			}
		} else if (kind == "gravel") {   // a crunch: a dull push plus many small stones clicking
			LP thud = new LP(260); HP hp = new HP(1200);
			for (int i = 0; i < n; i++) {
				double t = (double)i / R, e = Math.Min(1, t / 0.006) * Math.Exp(-t / (0.06 * sc));
				double grains = rng.NextDouble() < 0.12 * e ? N() * 3 : 0;
				b[i] = (float)(thud.Run(N()) * 2.2 * e + hp.Run(grains) * e);
			}
		} else if (kind == "sand") {     // a soft hiss and a muffled thud
			HP hp = new HP(700); LP lp = new LP(4500), thud = new LP(200);
			for (int i = 0; i < n; i++) {
				double t = (double)i / R, e = Math.Min(1, t / 0.012) * Math.Exp(-t / (0.07 * sc));
				b[i] = (float)(lp.Run(hp.Run(N())) * e * 0.9 + thud.Run(N()) * 1.5 * e);
			}
		} else {                         // snow: a squeaky, granular crunch
			BP bp = new BP(2300 * sc, 0.9); LP thud = new LP(220);
			double gate = 0;
			for (int i = 0; i < n; i++) {
				double t = (double)i / R, e = Math.Min(1, t / 0.015) * Math.Exp(-t / (0.08 * sc));
				if (i % 40 == 0) gate = rng.NextDouble() < 0.6 ? U(0.4, 1) : 0.05;
				b[i] = (float)(bp.Run(N()) * gate * e * 1.6 + thud.Run(N()) * e);
			}
		}
		FadeEnd(b, 0.01);
		Normalize(b, 0.8);
		return b;
	}

	// ---- effects ----------------------------------------------------------------------------------------------

	static float[] Splash() {
		int n = (int)(0.8 * R);
		float[] b = new float[n];
		BP bp = new BP(800, 0.7); LP lo = new LP(350);
		for (int i = 0; i < n; i++) {
			double t = (double)i / R, e = Math.Min(1, t / 0.01);
			b[i] = (float)(bp.Run(N()) * e * Math.Exp(-t / 0.16) + 0.9 * lo.Run(N()) * e * Math.Exp(-t / 0.25));
		}
		for (int k = 0; k < 7; k++) {
			int s0 = (int)(U(0.05, 0.5) * R), len = (int)(0.05 * R); double f0 = U(400, 800);
			for (int j = 0; j < len && s0 + j < n; j++) {
				double tt = (double)j / R;
				b[s0 + j] += (float)(0.12 * Math.Sin(TAU * f0 * (1 + tt / 0.05) * tt) * Math.Sin(Math.PI * j / len));
			}
		}
		FadeEnd(b, 0.05); Normalize(b, 0.7); return b;
	}
	static float[] Hurt() {      // a dull body blow
		int n = (int)(0.35 * R);
		float[] b = new float[n];
		LP lp = new LP(260); BP crack = new BP(700, 2); double ph = 0;
		for (int i = 0; i < n; i++) {
			double t = (double)i / R, f = 95 - 40 * Math.Min(1, t / 0.15);
			ph += TAU * f / R;
			b[i] = (float)(Math.Sin(ph) * Math.Exp(-t / 0.09) + lp.Run(N()) * 3 * Math.Exp(-t / 0.05) + crack.Run(N()) * 0.8 * Math.Exp(-t / 0.02));
		}
		FadeEnd(b, 0.02); Normalize(b, 0.8); return b;
	}
	static float[] Eat() {       // three bites
		int n = (int)(0.65 * R);
		float[] b = new float[n];
		foreach (double at in new double[] { 0, 0.2, 0.41 }) {
			BP bp = new BP(U(1500, 2100), 1.2); LP lp = new LP(300); int s0 = (int)(at * R);
			for (int j = 0; j < (int)(0.15 * R) && s0 + j < n; j++) {
				double t = (double)j / R, e = Math.Min(1, t / 0.004) * Math.Exp(-t / 0.04);
				double g = rng.NextDouble() < 0.3 ? 1 : 0.2;
				b[s0 + j] += (float)((bp.Run(N()) * g * 1.5 + lp.Run(N()) * 1.5) * e);
			}
		}
		FadeEnd(b, 0.02); Normalize(b, 0.6); return b;
	}
	static float[] Pop() {       // picking something up
		int n = (int)(0.09 * R);
		float[] b = new float[n];
		double ph = 0;
		for (int i = 0; i < n; i++) {
			double t = (double)i / R, f = 480 + 700 * (t / 0.09);
			ph += TAU * f / R;
			b[i] = (float)(Math.Sin(ph) * Math.Sin(Math.PI * t / 0.09));
		}
		Normalize(b, 0.4); return b;
	}
	static float[] Fizz() {      // lava meeting water, or burning
		int n = (int)(0.9 * R);
		float[] b = new float[n];
		HP hp = new HP(2500);
		for (int i = 0; i < n; i++) {
			double t = (double)i / R, e = Math.Min(1, t / 0.01) * Math.Exp(-t / 0.3);
			double crackle = rng.NextDouble() < 0.01 ? N() * 6 : 0;
			b[i] = (float)(hp.Run(N() + crackle) * e);
		}
		FadeEnd(b, 0.05); Normalize(b, 0.5); return b;
	}
	static float[] Glass(int v) { // a pane breaking: a burst and many small high rings
		rng = new Random(70 + v);
		int n = (int)(0.7 * R);
		float[] b = new float[n];
		HP hp = new HP(2000);
		for (int i = 0; i < (int)(0.05 * R); i++) b[i] += (float)(hp.Run(N()) * Math.Exp(-i / (0.012 * R)));
		for (int k = 0; k < 16; k++) {
			double f = U(2200, 7000), t0 = U(0, 0.12), d = U(0.04, 0.25), a = U(0.1, 0.35);
			int s0 = (int)(t0 * R);
			for (int j = 0; s0 + j < n; j++) {
				double t = (double)j / R; if (t > d * 6) break;
				b[s0 + j] += (float)(a * Math.Sin(TAU * f * t) * Math.Exp(-t / d));
			}
		}
		FadeEnd(b, 0.03); Normalize(b, 0.6); return b;
	}
	static float[] Sleep() {     // lying down: a soft rustle and a long low breath of a chord
		int n = (int)(2.5 * R);
		float[] b = new float[n];
		LP lp = new LP(1500);
		for (int i = 0; i < (int)(0.5 * R); i++) b[i] += (float)(lp.Run(N()) * 0.6 * Math.Sin(Math.PI * i / (0.5 * R)));
		foreach (int m in new int[] { 50, 57, 62, 65 }) Piano(b, 0.3, m, 0.15, 1.5);
		float[] o = Reverb(b, 0.85, 0.5, 0.8, 0.5); FadeEnd(o, 0.8); Normalize(o, 0.5); return o;
	}

	public static void MakeAll(string tmp) {
		string[] dirs = { "ambient", "eerie", "music", "steps", "fx" };
		foreach (string d in dirs) Directory.CreateDirectory(Path.Combine(tmp, d));
		Func<string, string, string> P = (d, f) => Path.Combine(Path.Combine(tmp, d), f + ".wav");
		rng = new Random(11); Wav(P("ambient", "wind"), Wind(16));
		rng = new Random(12); Wav(P("ambient", "cave"), Cave(20));
		rng = new Random(21); Wav(P("eerie", "groan"), Groan());
		rng = new Random(22); Wav(P("eerie", "knock"), Knock());
		rng = new Random(23); Wav(P("eerie", "sigh"), Sigh());
		rng = new Random(24); Wav(P("eerie", "rumble"), Rumble());
		rng = new Random(25); Wav(P("eerie", "drip"), Drip());
		Wav(P("music", "hollow"), Hollow());
		Wav(P("music", "lanterns"), Lanterns());
		Wav(P("music", "old_roads"), OldRoads());
		foreach (string k in new string[] { "grass", "stone", "wood", "gravel", "sand", "snow" })
			for (int v = 1; v <= 3; v++) Wav(P("steps", k + v), Step(k, v));
		rng = new Random(41); Wav(P("fx", "splash"), Splash());
		rng = new Random(42); Wav(P("fx", "hurt"), Hurt());
		rng = new Random(43); Wav(P("fx", "eat"), Eat());
		rng = new Random(44); Wav(P("fx", "pop"), Pop());
		rng = new Random(45); Wav(P("fx", "fizz"), Fizz());
		Wav(P("fx", "glass1"), Glass(1));
		Wav(P("fx", "glass2"), Glass(2));
		rng = new Random(46); Wav(P("fx", "sleep"), Sleep());
	}
}
'@

Add-Type -TypeDefinition $code -Language CSharp
$root = Split-Path -Parent (Split-Path -Parent $MyInvocation.MyCommand.Path)
$dir = Join-Path $root $Out
$ffmpeg = (Get-Command ffmpeg -ErrorAction SilentlyContinue)
if (-not $ffmpeg) { Write-Error "ffmpeg isn't on the PATH (winget install Gyan.FFmpeg)"; exit 1 }
$tmp = Join-Path ([IO.Path]::GetTempPath()) "crappycrafty_sounds"
if (Test-Path $tmp) { Remove-Item -Recurse -Force $tmp }
[Snd]::MakeAll($tmp)
# Vorbis quality: 1 for the loops and eerie sounds (dark, low sounds hide it), 2 for music, 4 for the short ones.
$quality = @{ "ambient" = "1"; "eerie" = "1"; "music" = "2"; "steps" = "4"; "fx" = "4" }
foreach ($folder in $quality.Keys) {
	New-Item -ItemType Directory -Force (Join-Path $dir $folder) | Out-Null
	Get-ChildItem (Join-Path $tmp $folder) -Filter *.wav | ForEach-Object {
		$out = Join-Path (Join-Path $dir $folder) ($_.BaseName + ".ogg")
		& $ffmpeg.Source -hide_banner -loglevel error -y -i $_.FullName -ac 1 -c:a libvorbis -q:a $quality[$folder] $out
	}
}
Remove-Item -Recurse -Force $tmp
$total = 0
Get-ChildItem -Recurse -Filter *.ogg $dir | ForEach-Object { $total += $_.Length; "{0,-24} {1,9:N0} bytes" -f $_.FullName.Substring($dir.Length + 1), $_.Length }
"total {0:N0} bytes" -f $total
