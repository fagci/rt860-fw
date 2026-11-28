using System;
using System.IO;
using System.Runtime.InteropServices;
using System.Runtime.Serialization;
using System.Runtime.Serialization.Formatters.Binary;
using System.Security;
using System.Security.Cryptography;
using System.Text;

namespace Ido_Update;

public class DesClass
{
	public static SecureString key = new SecureString();

	public static void DESSetKey()
	{
		key.AppendChar('c');
		key.AppendChar('o');
		key.AppendChar('m');
		key.AppendChar('e');
		key.AppendChar('h');
		key.AppendChar('e');
		key.AppendChar('r');
		key.AppendChar('e');
	}

	public static string fromSecurityString(SecureString ss)
	{
		return Marshal.PtrToStringBSTR(Marshal.SecureStringToBSTR(key));
	}

	public static string RSAEncryption(string express)
	{
		CspParameters cspParameters = new CspParameters();
		cspParameters.KeyContainerName = "rsa_hs";
		using RSACryptoServiceProvider rSACryptoServiceProvider = new RSACryptoServiceProvider(cspParameters);
		byte[] bytes = Encoding.Default.GetBytes(express);
		byte[] inArray = rSACryptoServiceProvider.Encrypt(bytes, fOAEP: false);
		return Convert.ToBase64String(inArray);
	}

	public static string RSAEncryption(object express)
	{
		CspParameters cspParameters = new CspParameters();
		cspParameters.KeyContainerName = "rsa_hs";
		using RSACryptoServiceProvider rSACryptoServiceProvider = new RSACryptoServiceProvider(cspParameters);
		MemoryStream memoryStream = new MemoryStream();
		IFormatter formatter = new BinaryFormatter();
		formatter.Serialize(memoryStream, express);
		memoryStream.Position = 0L;
		byte[] array = new byte[memoryStream.Length];
		memoryStream.Read(array, 0, array.Length);
		byte[] inArray = rSACryptoServiceProvider.Encrypt(array, fOAEP: false);
		return Convert.ToBase64String(inArray);
	}

	public static string RSADecrypt(string ciphertext)
	{
		CspParameters cspParameters = new CspParameters();
		cspParameters.KeyContainerName = "rsa_hs";
		using RSACryptoServiceProvider rSACryptoServiceProvider = new RSACryptoServiceProvider(cspParameters);
		byte[] rgb = Convert.FromBase64String(ciphertext);
		byte[] bytes = rSACryptoServiceProvider.Decrypt(rgb, fOAEP: false);
		return Encoding.Default.GetString(bytes);
	}

	public static object RSADecryptObj(string ciphertext)
	{
		CspParameters cspParameters = new CspParameters();
		cspParameters.KeyContainerName = "rsa_hs";
		using RSACryptoServiceProvider rSACryptoServiceProvider = new RSACryptoServiceProvider(cspParameters);
		byte[] rgb = Convert.FromBase64String(ciphertext);
		byte[] array = rSACryptoServiceProvider.Decrypt(rgb, fOAEP: false);
		MemoryStream memoryStream = new MemoryStream();
		IFormatter formatter = new BinaryFormatter();
		memoryStream.Write(array, 0, array.Length);
		memoryStream.Position = 0L;
		return formatter.Deserialize(memoryStream);
	}

	public static string DESEncrypt(string _strQ, string strKey)
	{
		byte[] bytes = Encoding.UTF8.GetBytes(_strQ);
		MemoryStream memoryStream = new MemoryStream();
		DESCryptoServiceProvider dESCryptoServiceProvider = new DESCryptoServiceProvider();
		CryptoStream cryptoStream = new CryptoStream(memoryStream, dESCryptoServiceProvider.CreateEncryptor(Encoding.UTF8.GetBytes(strKey), Encoding.UTF8.GetBytes(strKey)), CryptoStreamMode.Write);
		cryptoStream.Write(bytes, 0, bytes.Length);
		cryptoStream.FlushFinalBlock();
		return Convert.ToBase64String(memoryStream.ToArray()).Replace("+", "%");
	}

	public static string DESDecrypt(string _strQ, string strKey)
	{
		_strQ = _strQ.Replace("%", "+");
		byte[] array = Convert.FromBase64String(_strQ);
		MemoryStream memoryStream = new MemoryStream();
		DESCryptoServiceProvider dESCryptoServiceProvider = new DESCryptoServiceProvider();
		CryptoStream cryptoStream = new CryptoStream(memoryStream, dESCryptoServiceProvider.CreateDecryptor(Encoding.UTF8.GetBytes(strKey), Encoding.UTF8.GetBytes(strKey)), CryptoStreamMode.Write);
		cryptoStream.Write(array, 0, array.Length);
		cryptoStream.FlushFinalBlock();
		return Encoding.UTF8.GetString(memoryStream.ToArray());
	}
}
