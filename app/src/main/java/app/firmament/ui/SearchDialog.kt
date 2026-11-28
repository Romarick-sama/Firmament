package app.firmament.ui

import android.app.AlertDialog
import android.content.Context
import android.graphics.Color
import android.text.Editable
import android.text.InputType
import android.text.TextWatcher
import android.view.Gravity
import android.view.View
import android.view.ViewGroup
import android.view.WindowManager
import android.widget.BaseAdapter
import android.widget.EditText
import android.widget.LinearLayout
import android.widget.ListView
import android.widget.TextView
import app.firmament.Native

/** Boîte de recherche ; la recherche elle-même (accents, alias, latin…) est faite en C. */
object SearchDialog {

    fun show(context: Context, engine: Long, onPick: (Int) -> Unit) {
        val dp = context.resources.displayMetrics.density
        val pad = (16 * dp).toInt()
        val input = EditText(context).apply {
            hint = "Saturne, Cancer, Sirius, Lune…"
            inputType = InputType.TYPE_CLASS_TEXT or InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS
            setSingleLine()
        }
        var results = Native.search(engine, "", 400)
        val adapter = object : BaseAdapter() {
            override fun getCount() = results.size
            override fun getItem(position: Int) = results[position]
            override fun getItemId(position: Int) = position.toLong()
            override fun getView(position: Int, convertView: View?, parent: ViewGroup): View {
                val row = (convertView as? LinearLayout) ?: LinearLayout(context).apply {
                    orientation = LinearLayout.VERTICAL
                    setPadding(pad, (10 * dp).toInt(), pad, (10 * dp).toInt())
                    addView(TextView(context).apply { textSize = 17f; setTextColor(Color.WHITE) })
                    addView(TextView(context).apply { textSize = 13f; setTextColor(Color.rgb(160, 175, 200)) })
                }
                val id = results[position]
                (row.getChildAt(0) as TextView).text = Native.name(engine, id)
                (row.getChildAt(1) as TextView).text = Native.describeShort(engine, id)
                return row
            }
        }
        val list = ListView(context).apply { this.adapter = adapter }
        val layout = LinearLayout(context).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(pad, pad / 2, pad, 0)
            addView(input, LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT))
            addView(list, LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, (420 * dp).toInt()))
        }
        val dialog = AlertDialog.Builder(context, android.R.style.Theme_DeviceDefault_Dialog_Alert)
            .setTitle("Chercher un objet")
            .setView(layout)
            .setNegativeButton("Fermer", null)
            .create()
        input.addTextChangedListener(object : TextWatcher {
            override fun beforeTextChanged(s: CharSequence?, start: Int, count: Int, after: Int) = Unit
            override fun onTextChanged(s: CharSequence?, start: Int, before: Int, count: Int) = Unit
            override fun afterTextChanged(s: Editable?) {
                results = Native.search(engine, s?.toString() ?: "", 60)
                adapter.notifyDataSetChanged()
            }
        })
        list.setOnItemClickListener { _, _, position, _ ->
            onPick(results[position])
            dialog.dismiss()
        }
        dialog.window?.setGravity(Gravity.TOP)
        dialog.window?.setSoftInputMode(WindowManager.LayoutParams.SOFT_INPUT_STATE_VISIBLE)
        dialog.show()
        input.requestFocus()
    }
}
