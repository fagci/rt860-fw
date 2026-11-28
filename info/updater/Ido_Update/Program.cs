using System;
using System.Windows.Forms;

namespace Ido_Update;

internal static class Program
{
	[STAThread]
	private static void Main()
	{
		Application.EnableVisualStyles();
		Application.SetCompatibleTextRenderingDefault(false);
		Application.Run((Form)(object)new UpDate());
	}
}
