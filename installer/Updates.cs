// Whether there is a newer release. In the installer and in the launcher, see build.py.
using System;
using System.IO;
using System.Net;
using System.Reflection;

/// <summary>Asks GitHub which release is the latest. Nothing else is fetched or sent along.</summary>
static class Updates
{
	public const string Repository = "Danpiel/submarine-titans-remaster";
	public const string Page = "https://github.com/" + Repository + "/releases/latest", Agent = "Submarine-Titans-Remaster-Setup";
	static readonly string standIn = Environment.GetEnvironmentVariable("ST_UPDATES");	// For the tests
	public static readonly string Site = standIn ?? "https://github.com/" + Repository, Api = standIn == null ? "https://api.github.com/repos/" + Repository : standIn + "/api", Raw = standIn == null ? "https://raw.githubusercontent.com/" + Repository : standIn + "/raw";

	/// <summary>The version of this program, like 1.2.3.</summary>
	public static Version Own { get { var v = Assembly.GetExecutingAssembly().GetName().Version; return new Version(v.Major, v.Minor, v.Build); } }

	/// <summary>The latest release, or null when it can't be found out: without internet the installer works as always.</summary>
	public static Version Latest()
	{
		try
		{
			ServicePointManager.SecurityProtocol |= (SecurityProtocolType)3072;	// TLS 1.2
			var request = (HttpWebRequest)WebRequest.Create(Site + "/releases/latest");
			request.Method = "HEAD"; request.AllowAutoRedirect = false; request.UserAgent = Agent; request.Timeout = 10000;
			// The address of the latest release leads to the one with its number: .../releases/tag/v1.2.3
			using (var answer = request.GetResponse())
			{
				string to = answer.Headers["Location"] ?? ""; int i = to.LastIndexOf("/tag/v", StringComparison.Ordinal); Version latest;
				return i >= 0 && Version.TryParse(to.Substring(i + 6), out latest) ? latest : null;
			}
		}
		catch (Exception e) { if (e is WebException || e is IOException || e is InvalidOperationException || e is NotSupportedException || e is System.Security.SecurityException) return null; throw; }
	}
}
