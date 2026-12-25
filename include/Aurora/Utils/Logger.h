#ifndef AURORA_LOGGER_H
#define AURORA_LOGGER_H

namespace Aurora
{
	namespace Utils
	{

		class Logger
		{
		private:

			static Logger m_Logger;

		public:

			static Logger* Instance()
			{
				return &m_Logger;
			}

			void LogMessage(const char *message, ...);

			// Periodic measurements, not breadcrumbs: one append to Log.txt and nothing else -- no
			// UPDLOG.TXT copy and no card sync. LogMessage's per-line open/write/close of two files
			// plus two device syncs cost ~100 ms when the per-second report made four of them, which
			// was a stall every second of play in a development build. The next LogMessage syncs
			// whatever this left in the driver's cache.
			void LogTelemetry(const char *bytes, int length);
			void LogTelemetryf(const char *message, ...);

			// Empties Log.txt (development build, called once at boot).
			void ResetLog();

			// Pushes everything the card driver is still holding in RAM out to the memory stick.
			//
			// Needed because this console does NOT write a file's directory and FAT entries when the
			// file is closed -- it does that lazily, and an unhandled exception powers the console off
			// before "lazily" arrives. LogMessage calls this after every line for exactly that reason
			// (see Logger.cpp), and it is public because the same hazard applies to any file a caller
			// intends something else to open immediately afterwards. The installer is the caller that
			// matters: it writes a new EBOOT.PBP and hands it straight to loadexec, and loadexec reads
			// the file's size and cluster chain from the directory rather than from the cache.
			static void SyncCard();

		};
	}
}

#endif
